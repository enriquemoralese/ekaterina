#include "Vocal.h"

#include "Engine.h"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace ekaterina
{
namespace
{
constexpr double hopSeconds = 0.005;
constexpr double lowestHz = 65.0;
constexpr double highestHz = 1050.0;
constexpr double breathSeconds = 0.005;
constexpr double chokeSeconds = 0.008;
constexpr double partingSeconds = 0.008;
constexpr int controlBlock = 16;
constexpr int auditionKey = -2;
constexpr double sameMoment = 0.12;
constexpr double slowestTempo = 10.0;
constexpr double fastestTempo = 600.0;
constexpr double longestSong = 1.0e9;
constexpr double lateStart = 0.03;
constexpr double rounding = 1.0e-6;
constexpr float targetLevel = 0.2f;

struct Frame
{
    float midi = -1.0f;
    float level = -120.0f;
};

double toMidi (double hz) { return 69.0 + 12.0 * std::log2 (hz / 440.0); }
double toHz (double midi) { return 440.0 * std::exp2 ((midi - 69.0) / 12.0); }

/** Zero-phase low-pass with a windowed sinc, read every `step` samples. */
std::vector<float> lowpassed (const std::vector<float>& x, double cutoff, int reach, int step)
{
    std::vector<double> weights (size_t (2 * reach + 1));
    double total = 0.0;
    for (int i = -reach; i <= reach; ++i)
    {
        const double w = (0.5 + 0.5 * std::cos (M_PI * i / (reach + 1.0))) * (i == 0 ? 2.0 * cutoff : std::sin (2.0 * M_PI * cutoff * i) / (M_PI * i));
        weights[size_t (i + reach)] = w;
        total += w;
    }
    const int size = int (x.size());
    std::vector<float> out (size_t ((size + step - 1) / step));
    for (int n = 0; n < int (out.size()); ++n)
    {
        const int centre = n * step;
        double sum = 0.0;
        for (int i = std::max (-reach, -centre); i <= std::min (reach, size - 1 - centre); ++i)
            sum += weights[size_t (i + reach)] * double (x[size_t (centre + i)]);
        out[size_t (n)] = float (sum / total);
    }
    return out;
}

/** Period of one window with the YIN difference function, in samples. Zero when it is not clearly periodic. */
double periodAt (const float* x, int count, int shortest, int longest)
{
    const int window = count - longest - 2;
    if (window < longest)
        return 0.0;
    std::array<float, 512> d {};
    double running = 0.0;
    for (int lag = 1; lag <= longest + 1; ++lag)
    {
        float sum = 0.0f;
        for (int i = 0; i < window; ++i)
        {
            const float e = x[i] - x[i + lag];
            sum += e * e;
        }
        running += double (sum);
        d[size_t (lag)] = running > 0.0 ? float (double (sum) * lag / running) : 1.0f;
    }
    const int deepest = int (std::min_element (d.begin() + shortest, d.begin() + longest + 1) - d.begin());
    const float limit = std::min (0.15f, d[size_t (deepest)] + 0.05f);
    int best = deepest;
    for (int lag = shortest; lag < best; ++lag)
        if (d[size_t (lag)] < limit)
            best = lag;
    if (d[size_t (best)] > 0.32f)
        return 0.0;
    while (best < longest && d[size_t (best + 1)] < d[size_t (best)])
        ++best;
    const auto valley = [&d] (int lag)
    {
        const double before = d[size_t (lag - 1)];
        const double here = d[size_t (lag)];
        const double after = d[size_t (lag + 1)];
        const double curve = before - 2.0 * here + after;
        return curve > 0.0 ? here - 0.125 * (before - after) * (before - after) / curve : here;
    };
    for (int lag = std::max (shortest, 2 * best - 2); 2 * best + 2 <= longest && lag <= 2 * best + 2; ++lag)
        if (d[size_t (lag)] <= d[size_t (lag - 1)] && d[size_t (lag)] <= d[size_t (lag + 1)] && valley (best) > 0.02 && valley (lag) < 0.3 * valley (best))
        {
            best = lag;
            break;
        }
    const double a = d[size_t (best - 1)];
    const double b = d[size_t (best)];
    const double c = d[size_t (best + 1)];
    const double bend = a - 2.0 * b + c;
    return best + (bend > 0.0 ? 0.5 * (a - c) / bend : 0.0);
}

std::vector<Frame> track (const std::vector<float>& mono, double rate, const std::function<bool()>& stop)
{
    const int step = std::max (1, int (std::lround (rate / 11025.0)));
    const auto x = lowpassed (mono, 0.42 / step, 10 * step, step);
    const double slow = rate / step;
    const int longest = std::min (500, int (slow / lowestHz));
    const int shortest = std::max (2, int (slow / highestHz));
    const int window = int (0.027 * slow) + longest + 2;
    std::vector<Frame> frames (size_t (double (mono.size()) / rate / hopSeconds) + 1);
    std::vector<float> part (size_t (window), 0.0f);
    for (size_t f = 0; f < frames.size(); ++f)
    {
        if (f % 256 == 0 && stop())
            return {};
        const int from = int (double (f) * hopSeconds * slow) - window / 2;
        double energy = 0.0;
        for (int i = 0; i < window; ++i)
        {
            const int at = from + i;
            part[size_t (i)] = at >= 0 && at < int (x.size()) ? x[size_t (at)] : 0.0f;
        }
        const int near = int (0.006 * slow);
        for (int i = window / 2 - near; i < window / 2 + near; ++i)
            energy += double (part[size_t (i)]) * double (part[size_t (i)]);
        frames[f].level = float (10.0 * std::log10 (energy / (2.0 * near) + 1.0e-12));
        if (frames[f].level < -75.0f)
            continue;
        if (const double period = periodAt (part.data(), window, shortest, longest); period > 0.0)
            frames[f].midi = float (toMidi (slow / period));
    }
    const auto raw = frames;
    for (size_t f = 0; f < frames.size(); ++f)
    {
        if (raw[f].midi < 0.0f)
            continue;
        std::array<float, 25> around {};
        size_t n = 0;
        for (size_t k = f - std::min<size_t> (f, 12); k <= std::min (f + 12, frames.size() - 1); ++k)
            if (raw[k].midi >= 0.0f)
                around[n++] = raw[k].midi;
        std::nth_element (around.begin(), around.begin() + long (n / 2), around.begin() + long (n));
        const float middle = around[n / 2];
        if (n < 5)
            frames[f].midi = -1.0f;
        else if (std::abs (raw[f].midi - middle) > 9.0f)
            frames[f].midi = raw[f].midi + 12.0f * std::round ((middle - raw[f].midi) / 12.0f);
    }
    return frames;
}

const Frame& frameAt (const std::vector<Frame>& frames, double seconds)
{
    return frames[std::min (frames.size() - 1, size_t (std::max (0.0, seconds / hopSeconds + 0.5)))];
}

/** Finds the place near a guess whose surroundings look most like the previous pulse. */
int alike (const std::vector<float>& x, int previous, int guess, int reach, int half, int stride)
{
    int best = guess;
    double top = -2.0;
    for (int at = guess - reach; at <= guess + reach; ++at)
    {
        double cross = 0.0;
        double a = 1.0e-12;
        double b = 1.0e-12;
        for (int i = -half; i <= half; i += stride)
        {
            const int p = previous + i;
            const int q = at + i;
            if (p < 0 || q < 0 || p >= int (x.size()) || q >= int (x.size()))
                continue;
            cross += double (x[size_t (p)]) * double (x[size_t (q)]);
            a += double (x[size_t (p)]) * double (x[size_t (p)]);
            b += double (x[size_t (q)]) * double (x[size_t (q)]);
        }
        const double score = cross / std::sqrt (a * b) - 0.02 * std::abs (at - guess) / std::max (1, reach);
        if (score > top)
        {
            top = score;
            best = at;
        }
    }
    return best;
}

std::vector<PitchMark> markPulses (const std::vector<float>& mono, const std::vector<Frame>& frames, double rate, const std::function<bool()>& stop)
{
    const int stride = std::max (2, int (rate / 22050.0));
    std::vector<PitchMark> marks;
    const int size = int (mono.size());
    const int breath = int (breathSeconds * rate);
    int at = breath;
    bool singing = false;
    while (at < size)
    {
        if (marks.size() % 256 == 0 && stop())
            return {};
        const float midi = frameAt (frames, at / rate).midi;
        if (midi < 0.0f)
        {
            marks.push_back ({ at, float (breath), -1.0f, -1.0f });
            singing = false;
            at += breath;
            continue;
        }
        const double period = rate / toHz (midi);
        if (! singing)
        {
            int top = at;
            for (int i = at; i < std::min (size, at + int (period)); ++i)
                if (std::abs (mono[size_t (i)]) > std::abs (mono[size_t (top)]))
                    top = i;
            at = top;
            singing = true;
        }
        marks.push_back ({ at, float (period), midi, midi });
        const int guess = at + int (std::lround (period));
        at = std::max (at + int (0.6 * period), alike (mono, at, guess, std::max (1, int (0.12 * period)), int (0.5 * period), stride));
    }
    return marks;
}

/** What each pulse would be without vibrato or drift: the middle of the pitch around it. */
void steady (std::vector<PitchMark>& marks, double rate)
{
    std::vector<float> around;
    size_t from = 0;
    size_t to = 0;
    const int reach = int (0.11 * rate);
    for (size_t i = 0; i < marks.size(); ++i)
    {
        while (marks[from].at < marks[i].at - reach)
            ++from;
        while (to < marks.size() && marks[to].at <= marks[i].at + reach)
            ++to;
        if (marks[i].midi < 0.0f)
            continue;
        around.clear();
        size_t low = i;
        while (low > from && marks[low - 1].midi >= 0.0f)
            --low;
        for (size_t k = low; k < to && marks[k].midi >= 0.0f; ++k)
            around.push_back (marks[k].midi);
        std::nth_element (around.begin(), around.begin() + long (around.size() / 2), around.end());
        marks[i].steady = around[around.size() / 2];
    }
}

/** Cuts at silences and, for notes, at new attacks and where the melody moves to another note. */
std::vector<VocalCut> findCuts (const std::vector<Frame>& frames, double rate, int size, VocalCutting cutting)
{
    std::vector<float> levels;
    for (const auto& f : frames)
        levels.push_back (f.level);
    std::sort (levels.begin(), levels.end());
    const float loud = levels[size_t (0.95 * double (levels.size() - 1))];
    const float quiet = std::max (loud - 34.0f, std::min (loud - 18.0f, levels[size_t (0.05 * double (levels.size() - 1))] + 6.0f));
    const int count = int (frames.size());
    std::vector<std::pair<int, int>> parts;
    const auto middleOf = [&] (int from, int to)
    {
        std::array<float, 32> pitch {};
        size_t n = 0;
        for (int f = std::max (0, from); f < std::min (count, to) && n < pitch.size(); ++f)
            if (frames[size_t (f)].midi >= 0.0f && frames[size_t (f)].level >= quiet)
                pitch[n++] = frames[size_t (f)].midi;
        if (n < 12)
            return -1.0f;
        std::sort (pitch.begin(), pitch.begin() + long (n));
        return 0.5f * (pitch[n / 12] + pitch[n - 1 - n / 12]);
    };
    std::vector<float> leap (size_t (count), 0.0f);
    for (int f = 0; f < count; ++f)
    {
        const float before = middleOf (f - 34, f - 2);
        const float after = middleOf (f + 2, f + 34);
        if (before >= 0.0f && after >= 0.0f)
            leap[size_t (f)] = std::abs (after - before);
    }
    const auto turns = [&] (int f)
    {
        if (leap[size_t (f)] < 0.8f)
            return false;
        for (int k = std::max (0, f - 20); k <= std::min (count - 1, f + 20); ++k)
            if (leap[size_t (k)] > leap[size_t (f)] || (k < f && leap[size_t (k)] >= leap[size_t (f)]))
                return false;
        return true;
    };
    const auto level = [&] (int f) { return frames[size_t (std::clamp (f, 0, count - 1))].level; };
    for (int f = 0; f < count;)
    {
        if (level (f) < quiet)
        {
            ++f;
            continue;
        }
        int end = f;
        int silent = 0;
        while (end < count && silent < 12)
            silent = level (end++) < quiet ? silent + 1 : 0;
        const int last = end - silent;
        int start = f;
        for (int k = f + 18; k < last - 18 && cutting == VocalCutting::notes; ++k)
        {
            float dip = 0.0f;
            for (int b = 1; b <= 10; ++b)
                dip = std::min (dip, level (k - b) - level (k + 4));
            const bool struck = dip < -9.0f && level (k) < level (k + 3) && level (k + 4) > loud - 22.0f;
            if ((struck || turns (k)) && k - start >= 24)
            {
                int at = k;
                for (int b = 1; b <= 10 && struck; ++b)
                    if (level (k - b) < level (at))
                        at = k - b;
                parts.emplace_back (start, at);
                start = at;
                k += 18;
            }
        }
        if (last - start >= 16)
            parts.emplace_back (start, last);
        else if (! parts.empty() && parts.back().second == start)
            parts.back().second = last;
        f = end;
    }
    if (int (parts.size()) > VocalKit::largest)
    {
        const auto strength = [&] (const std::pair<int, int>& p)
        {
            float top = -120.0f;
            for (int f = p.first; f < p.second; ++f)
                top = std::max (top, level (f));
            return top + 6.0f * std::min (1.0f, float (p.second - p.first) / 60.0f);
        };
        auto ranked = parts;
        std::nth_element (ranked.begin(), ranked.begin() + VocalKit::largest, ranked.end(), [&] (const auto& a, const auto& b) { return strength (a) > strength (b); });
        ranked.resize (size_t (VocalKit::largest));
        std::sort (ranked.begin(), ranked.end());
        parts = std::move (ranked);
    }
    std::vector<VocalCut> cuts;
    for (const auto& [from, to] : parts)
        cuts.push_back ({ std::max (0, int ((from * hopSeconds - 0.004) * rate)), std::min (size, int ((to * hopSeconds + 0.012) * rate)), std::to_string (cuts.size() + 1) });
    for (size_t i = 1; i < cuts.size(); ++i)
        cuts[i - 1].end = std::min (cuts[i - 1].end, cuts[i].start);
    return cuts;
}

void describe (VocalSlice& s, const VocalKit& kit)
{
    const auto& marks = kit.marks;
    const auto position = [&] (int at) { return int (std::lower_bound (marks.begin(), marks.end(), at, [] (const PitchMark& m, int v) { return m.at < v; }) - marks.begin()); };
    s.firstMark = std::min (position (s.start), int (marks.size()) - 1);
    s.lastMark = std::clamp (position (s.end) - 1, s.firstMark, int (marks.size()) - 1);

    const float* x = kit.audio.data() + VocalKit::padding;
    const int block = std::max (1, std::min (s.end - s.start, int (0.08 * kit.rate)));
    double loudest = 1.0e-9;
    for (int at = s.start; at + block <= s.end; at += std::max (1, block / 3))
    {
        double sum = 0.0;
        for (int i = 0; i < block; ++i)
            sum += double (x[at + i]) * double (x[at + i]);
        loudest = std::max (loudest, std::sqrt (sum / block));
    }
    s.gain = std::min (float (targetLevel / loudest), 16.0f);

    std::vector<std::pair<float, float>> sung;
    float voiced = 0.0f;
    float all = 0.0f;
    for (int m = s.firstMark; m <= s.lastMark; ++m)
    {
        const auto& mark = marks[size_t (m)];
        all += mark.period;
        if (mark.midi < 0.0f)
            continue;
        double energy = 0.0;
        for (int i = 0; i < int (mark.period); ++i)
            energy += std::abs (double (x[std::min (kit.length() - 1, mark.at + i)]));
        voiced += mark.period;
        sung.emplace_back (mark.midi, float (energy));
    }
    if (voiced < 0.3f * all || sung.size() < 6)
        return;
    std::sort (sung.begin(), sung.end());
    const float total = std::accumulate (sung.begin(), sung.end(), 0.0f, [] (float sum, const auto& p) { return sum + p.second; });
    float sum = 0.0f;
    for (const auto& [midi, weight] : sung)
        if ((sum += weight) >= 0.5f * total)
        {
            s.root = midi;
            break;
        }

    int bestFrom = 0;
    int bestTo = 0;
    int from = -1;
    for (int m = s.firstMark; m <= s.lastMark + 1; ++m)
    {
        const bool calm = m <= s.lastMark && marks[size_t (m)].midi >= 0.0f && std::abs (marks[size_t (m)].steady - s.root) < 0.8f;
        if (calm && from < 0)
            from = m;
        if (! calm && from >= 0)
        {
            if (marks[size_t (m - 1)].at - marks[size_t (from)].at > bestTo - bestFrom)
            {
                bestFrom = marks[size_t (from)].at;
                bestTo = marks[size_t (m - 1)].at;
            }
            from = -1;
        }
    }
    const int span = bestTo - bestFrom;
    if (s.end - s.start > int (1.2 * kit.rate) && 2 * span < s.end - s.start)
    {
        double sine = 0.0;
        double cosine = 0.0;
        for (int m = s.firstMark; m <= s.lastMark; ++m)
            if (const auto& mark = marks[size_t (m)]; mark.midi >= 0.0f)
            {
                sine += double (mark.period) * std::sin (2.0 * M_PI * double (mark.steady));
                cosine += double (mark.period) * std::cos (2.0 * M_PI * double (mark.steady));
            }
        s.root = 60.0f + float (std::atan2 (sine, cosine) / (2.0 * M_PI));
        s.melody = true;
    }
    else if (span > int (0.25 * kit.rate))
    {
        s.loopStart = bestFrom + span * 3 / 10;
        s.loopEnd = bestFrom + span * 8 / 10;
    }
}

/** The key whose notes hold the voice best, from the length sung on each one. */
void findKey (VocalKit& kit)
{
    constexpr std::array<double, 12> major { 6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88 };
    constexpr std::array<double, 12> minor { 6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17 };
    std::array<double, 12> sung {};
    for (const auto& s : kit.slices)
        for (int m = s.firstMark; m <= s.lastMark && s.root >= 0.0f; ++m)
            if (const auto& mark = kit.marks[size_t (m)]; mark.midi >= 0.0f)
                sung[size_t (int (std::lround (mark.steady)) % 12)] += double (mark.period) / kit.rate;
    double best = -1.0e9;
    for (int scale = 0; scale < 2; ++scale)
    {
        const auto& shape = scale == 0 ? minor : major;
        const double middle = std::accumulate (shape.begin(), shape.end(), 0.0) / 12.0;
        double size = 0.0;
        for (const double x : shape)
            size += (x - middle) * (x - middle);
        for (int key = 0; key < 12; ++key)
        {
            double score = 0.0;
            for (int i = 0; i < 12; ++i)
                score += sung[size_t ((key + i) % 12)] * (shape[size_t (i)] - middle);
            score /= std::sqrt (size);
            if (score > best + 1.0e-9)
            {
                best = score;
                kit.key = key;
                kit.scale = scale;
            }
        }
    }
}

/** Small repeatable random source, so a seed always gives the same chop. */
class Dice
{
public:
    explicit Dice (uint32_t seed) noexcept : state (seed * 2654435761u + 0x9e3779b9u) {}
    float roll() noexcept
    {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return float (state >> 8) / 16777216.0f;
    }
    int below (int n) noexcept { return std::min (n - 1, int (roll() * float (n))); }

private:
    uint32_t state;
};
}

std::unique_ptr<VocalKit> analyseVocal (const std::vector<float>& mono, double rate, const std::vector<VocalCut>& cuts, const std::string& name, VocalCutting cutting, const std::function<bool()>& shouldCancel)
{
    const std::function<bool()> stop = shouldCancel != nullptr ? shouldCancel : [] { return false; };
    auto kit = std::make_unique<VocalKit>();
    kit->name = name;
    kit->rate = rate;
    if (rate < 16000.0 || double (mono.size()) < 0.05 * rate || ! std::all_of (mono.begin(), mono.end(), [] (float x) { return std::isfinite (x); }))
        return kit;
    const auto [low, high] = std::minmax_element (mono.begin(), mono.end());
    if (! (std::max (-*low, *high) > 1.0e-4f))
        return kit;
    const auto frames = track (mono, rate, stop);
    if (frames.empty())
        return kit;
    kit->marks = markPulses (mono, frames, rate, stop);
    if (kit->marks.empty())
        return kit;
    steady (kit->marks, rate);
    const std::vector<float> pad (size_t (VocalKit::padding), 0.0f);
    const auto padded = [&pad] (const std::vector<float>& x)
    {
        std::vector<float> out (pad);
        out.reserve (x.size() + 2 * pad.size());
        out.insert (out.end(), x.begin(), x.end());
        out.insert (out.end(), pad.begin(), pad.end());
        return out;
    };
    kit->audio = padded (mono);
    kit->soft = padded (lowpassed (mono, 0.23, 24, 1));
    const auto places = cuts.empty() ? findCuts (frames, rate, int (mono.size()), cutting) : cuts;
    for (const auto& c : places)
    {
        VocalSlice s;
        s.start = std::clamp (c.start, 0, int (mono.size()));
        s.end = std::clamp (c.end, 0, int (mono.size()));
        s.name = c.name;
        if (s.end - s.start < int (0.03 * rate) || int (kit->slices.size()) >= VocalKit::largest)
            continue;
        describe (s, *kit);
        kit->slices.push_back (std::move (s));
    }
    findKey (*kit);
    return kit;
}

float nearestInKey (float midi, int key, int scale) noexcept
{
    if (scale > 1)
        return std::round (midi);
    constexpr std::array<std::array<int, 7>, 2> scales { { { 0, 2, 3, 5, 7, 8, 10 }, { 0, 2, 4, 5, 7, 9, 11 } } };
    float best = std::round (midi);
    float distance = 100.0f;
    for (int octave = -1; octave <= 1; ++octave)
        for (const int degree : scales[size_t (std::clamp (scale, 0, 1))])
        {
            const float note = float (12 * (int (std::floor ((midi - float (key)) / 12.0f)) + octave) + key + degree);
            if (std::abs (note - midi) < distance)
            {
                distance = std::abs (note - midi);
                best = note;
            }
        }
    return best;
}

void leaveSpoken (VocalKit& kit) noexcept
{
    kit.spoken = true;
    for (auto& s : kit.slices)
    {
        s.root = -1.0f;
        s.melody = false;
        s.loopStart = s.loopEnd = 0;
    }
}

double paceToFit (double seconds, double bpm) noexcept
{
    const double beats = seconds * bpm / 60.0;
    return beats / (beats < 1.5 ? 1.0 : 2.0 * std::max (1.0, std::round (0.5 * beats)));
}

int shiftToKey (const VocalKit& kit, int key, int scale) noexcept
{
    if (scale > 1)
        return 0;
    const int minor = kit.scale == 0 ? kit.key : kit.key + 9;
    const int wanted = scale == 0 ? key : key + 9;
    return (wanted - minor + 30) % 12 - 6;
}

ChopPattern makeChop (const VocalKit& kit, int bank, int seed, float density, int key, int scale) noexcept
{
    ChopPattern made;
    const int total = int (kit.slices.size());
    if (total == 0)
        return made;
    const int shift = shiftToKey (kit, key, scale);
    if (scale > 1)
    {
        key = kit.key;
        scale = kit.scale;
    }
    int first = std::clamp (bank, 0, (total - 1) / bankSize) * bankSize;
    int size = std::min (bankSize, total - first);
    if (size < 3)
    {
        first = 0;
        size = std::min (total, VocalKit::largest);
    }
    Dice dice (uint32_t (seed) + 77u);
    std::array<int, 4> hook {};
    const int parts = std::min (size, 2 + dice.below (3));
    for (int i = 0; i < parts; ++i)
    {
        int best = first + dice.below (size);
        float top = -1.0f;
        for (int attempt = 0; attempt < 6; ++attempt)
        {
            const int pick = first + dice.below (size);
            const auto& s = kit.slices[size_t (pick)];
            const float seconds = float (double (s.end - s.start) / kit.rate);
            const bool repeated = std::find (hook.begin(), hook.begin() + i, pick) != hook.begin() + i;
            const float worth = (s.root >= 0.0f ? 1.0f : 0.35f) + (seconds > 0.12f ? 0.5f : 0.0f) + 0.4f * dice.roll() - (repeated ? 1.5f : 0.0f);
            if (worth > top)
            {
                top = worth;
                best = pick;
            }
        }
        hook[size_t (i)] = best;
    }

    constexpr std::array<float, 16> weight { 1.0f, 0.12f, 0.4f, 0.75f, 0.25f, 0.12f, 0.85f, 0.2f, 0.45f, 0.15f, 0.55f, 0.75f, 0.2f, 0.2f, 0.8f, 0.3f };
    constexpr std::array<int, 5> minor { 0, 3, 5, 7, 10 };
    constexpr std::array<int, 5> major { 0, 2, 4, 7, 9 };
    const auto& degrees = scale == 1 ? major : minor;
    std::array<bool, 32> on {};
    const int wanted = 3 + int (std::lround (8.0f * std::clamp (density, 0.0f, 1.0f)));
    std::array<std::pair<float, int>, 16> order {};
    for (int i = 0; i < 16; ++i)
        order[size_t (i)] = { weight[size_t (i)] * (0.45f + dice.roll()), i };
    std::sort (order.begin(), order.end(), [] (const auto& a, const auto& b) { return a.first > b.first; });
    for (int i = 0; i < wanted; ++i)
        on[size_t (order[size_t (i)].second)] = on[size_t (order[size_t (i)].second + 16)] = true;
    on[16 + size_t (dice.below (4)) + 8] = true;
    if (dice.roll() < 0.35f + 0.4f * density)
        on[28] = on[29] = on[30] = on[31] = true;
    else
        on[30] = dice.roll() < 0.6f;

    int walk = dice.below (3);
    std::array<ChopStep, 16> bar {};
    for (int step = 0; step < 32; ++step)
    {
        if (! on[size_t (step)])
            continue;
        int next = step + 1;
        while (next < 32 && ! on[size_t (next)])
            ++next;
        ChopStep s;
        const bool echoed = step >= 16 && step < 26 && bar[size_t (step - 16)].level > 0.0f && on[size_t (step - 16)];
        if (echoed)
            s = bar[size_t (step - 16)];
        else
        {
            const bool stutter = step > 28 && on[size_t (step - 1)] && made.count > 0;
            if (stutter)
            {
                s = made.steps[size_t (made.count - 1)];
                s.level *= 0.92f;
            }
            else
            {
                s.slice = hook[size_t (dice.roll() < 0.5f ? 0 : dice.below (parts))];
                walk = std::clamp (walk + dice.below (4) - (walk > 2 ? 2 : 1), 0, 4);
                const float root = kit.slices[size_t (s.slice)].root;
                const float around = root >= 0.0f ? root : 60.0f;
                float note = float (key + degrees[size_t (walk)]);
                note += 12.0f * std::round ((around - note) / 12.0f);
                s.note = kit.spoken ? 60.0f : kit.slices[size_t (s.slice)].melody ? float (60 + shift) : note;
                s.formant = dice.roll() < 0.15f ? (dice.roll() < 0.5f ? 4.0f : -4.0f) : 0.0f;
                s.level = weight[size_t (step % 16)] > 0.5f ? 1.0f : 0.8f;
            }
        }
        s.start = step;
        s.length = float (next - step) * (dice.roll() < 0.3f ? 0.5f : 0.92f);
        if (step < 16)
            bar[size_t (step)] = s;
        made.steps[size_t (made.count++)] = s;
    }
    return made;
}

VocalPlayer::VocalPlayer()
{
    for (size_t i = 0; i < vocalCount; ++i)
        values[i].store (vocalDescriptions[i].initial);
}

void VocalPlayer::set (size_t index, float value) noexcept
{
    const auto& d = vocalDescriptions[index];
    values[index].store (std::isfinite (value) ? std::clamp (value, d.minimum, d.maximum) : d.initial, std::memory_order_relaxed);
}

void VocalPlayer::prepare (double sampleRate) noexcept
{
    fs = std::isfinite (sampleRate) && sampleRate >= 8000.0 ? sampleRate : 48000.0;
    silence();
    levelNow = std::pow (10.0f, get (Vocal::level) / 20.0f);
}

void VocalPlayer::silence() noexcept
{
    for (auto& v : voices)
        v.active = false;
    heldCount = 0;
    patternRuns = false;
    pedal = false;
    lowCut = {};
    slicePlaying = -1;
    stepPlaying = -1.0f;
}

void VocalPlayer::releaseAll() noexcept
{
    heldCount = 0;
    for (auto& v : voices)
        fade (v, 0.03);
    stopPattern();
}

bool VocalPlayer::isIdle() const noexcept
{
    return (heldCount == 0 || get (Vocal::mode) < 1.5f) && std::none_of (voices.begin(), voices.end(), [] (const Voice& v) { return v.active; });
}

void VocalPlayer::setTransport (double bpm, double beat, bool isRolling) noexcept
{
    tempo = std::isfinite (bpm) ? std::clamp (bpm, slowestTempo, fastestTempo) : 124.0;
    songBeat = std::abs (beat) < longestSong ? beat : 0.0;
    rolling = isRolling;
}

void VocalPlayer::fade (Voice& v, double seconds) noexcept
{
    if (! v.active)
        return;
    v.released = true;
    v.releaseStep = std::max (v.releaseStep, float (1.0 / (std::max (0.002, seconds) * fs)));
}

void VocalPlayer::stopPattern() noexcept
{
    patternRuns = false;
    stepPlaying = -1.0f;
}

void VocalPlayer::follow (const MidiEvent& e) noexcept
{
    if (const int type = e.status & 0xF0; type == 0xE0 || (type == 0xB0 && e.data1 == 64))
        handle (e);
}

void VocalPlayer::handle (const MidiEvent& e) noexcept
{
    const int type = e.status & 0xF0;
    if (type == 0x90 && e.data2 > 0)
        noteOn (e.data1 & 127, e.data2 & 127);
    else if (type == 0x90 || type == 0x80)
        noteOff (e.data1 & 127);
    else if (type == 0xB0 && e.data1 == 64)
    {
        pedal = e.data2 >= 64;
        if (! pedal)
            for (auto& v : voices)
                if (v.active && v.key >= 0 && std::find (held.begin(), held.begin() + heldCount, v.key) == held.begin() + heldCount)
                    letGo (v);
    }
    else if (type == 0xE0)
    {
        wheel = double (int (e.data1) + 128 * int (e.data2) - 8192) / 8192.0;
        bend = wheel * double (bendRange);
    }
    else if (type == 0xB0 && (e.data1 == 120 || e.data1 == 123))
        releaseAll();
}

void VocalPlayer::noteOn (int note, int velocity) noexcept
{
    const bool first = heldCount == 0;
    if (heldCount == int (held.size()))
    {
        std::move (held.begin() + 1, held.end(), held.begin());
        --heldCount;
    }
    held[size_t (heldCount++)] = note;
    if (kit == nullptr || kit->slices.empty())
        return;
    const int total = int (kit->slices.size());
    const int chosen = std::min (int (std::lround (get (Vocal::slice))), total - 1);
    const float level = std::pow (float (velocity) / 127.0f, 0.8f);
    const int mode = int (std::lround (get (Vocal::mode)));
    if (mode == 0)
        sing (note, chosen, note, 0.0, level, -1.0, false);
    else if (mode == 1)
    {
        const int pad = chosen / bankSize * bankSize + note - firstPad;
        if (pad < 0 || pad >= total)
            return;
        const auto& s = kit->slices[size_t (pad)];
        const int key = int (std::lround (get (Vocal::key)));
        const int scale = int (std::lround (get (Vocal::scale)));
        const float target = s.root < 0.0f ? 60.0f : s.melody ? float (60 + shiftToKey (*kit, key, scale)) : nearestInKey (s.root, key, scale);
        sing (note, pad, double (target), 0.0, level, -1.0, true);
    }
    else if (first)
    {
        patternBeat = 0.0;
        patternRuns = false;
    }
}

void VocalPlayer::noteOff (int note) noexcept
{
    const auto end = std::remove (held.begin(), held.begin() + heldCount, note);
    heldCount = int (end - held.begin());
    if (get (Vocal::mode) > 1.5f)
    {
        if (heldCount == 0)
        {
            for (auto& v : voices)
                fade (v, get (Vocal::release));
            stopPattern();
        }
        return;
    }
    if (pedal)
        return;
    for (auto& v : voices)
        if (v.key == note && ! v.released)
            letGo (v);
}

void VocalPlayer::letGo (Voice& v) noexcept
{
    if (get (Vocal::whole) > 0.5f)
        v.loops = false;
    else
        fade (v, get (Vocal::release));
}

void VocalPlayer::sing (int key, int slice, double note, double formant, float level, double seconds, bool choke) noexcept
{
    if (choke)
        for (auto& v : voices)
            fade (v, chokeSeconds);
    Voice* chosen = nullptr;
    for (auto& v : voices)
        if (! v.active)
        {
            chosen = &v;
            break;
        }
    if (chosen == nullptr)
        chosen = &*std::min_element (voices.begin(), voices.end(), [] (const Voice& a, const Voice& b) { return a.released != b.released ? a.released : a.order < b.order; });
    const auto& s = kit->slices[size_t (slice)];
    Voice& v = *chosen;
    v = {};
    v.active = true;
    v.key = key;
    v.slice = slice;
    v.note = note;
    v.formant = formant;
    v.gain = level * s.gain;
    v.remaining = seconds < 0.0 ? -1.0 : seconds * fs;
    v.loops = key != auditionKey && get (Vocal::mode) < 0.5f && s.loopEnd > s.loopStart;
    v.order = ++counter;
    const float wide = get (Vocal::doubling);
    v.singers = wide > 0.01f ? 3 : 1;
    const float side = 0.62f * wide;
    const float share = 1.0f / std::sqrt (1.0f + 2.0f * side * side);
    for (int i = 0; i < v.singers; ++i)
    {
        auto& who = v.singer[size_t (i)];
        who.position = s.start;
        who.mark = s.firstMark;
        who.detune = i == 0 ? 0.0 : i == 1 ? -0.09 : 0.08;
        who.formant = i == 0 ? 0.0 : i == 1 ? -0.35 : 0.3;
        who.wait = i == 0 ? 0.0 : (i == 1 ? 0.013 : 0.021) * fs;
        who.left = share * (i == 0 ? 1.0f : i == 1 ? 1.35f * side : 0.25f * side);
        who.right = share * (i == 0 ? 1.0f : i == 1 ? 0.25f * side : 1.35f * side);
        who.untouched = isUntouched (v, who);
    }
}

double VocalPlayer::pace (const VocalSlice& s) const noexcept
{
    const double speed = double (get (Vocal::speed));
    return get (Vocal::fit) > 0.5f ? speed * paceToFit (double (s.end - s.start) / kit->rate / speed, tempo) : speed;
}

bool VocalPlayer::isUntouched (const Voice& v, const Singer& who) const noexcept
{
    constexpr double near = 1.0e-3;
    return kit->spoken && std::abs (v.note + bend + who.detune - 60.0) < near && std::abs (double (get (Vocal::formant)) + v.formant + who.formant) < near && std::abs (pace (kit->slices[size_t (v.slice)]) - 1.0) < near;
}

void VocalPlayer::layGrain (Voice& v, Singer& who) noexcept
{
    const auto& s = kit->slices[size_t (v.slice)];
    const auto& marks = kit->marks;
    const double toOut = fs / kit->rate;
    while (who.mark < s.lastMark && std::abs (marks[size_t (who.mark + 1)].at - who.position) <= std::abs (marks[size_t (who.mark)].at - who.position))
        ++who.mark;
    while (who.mark > s.firstMark && std::abs (marks[size_t (who.mark - 1)].at - who.position) < std::abs (marks[size_t (who.mark)].at - who.position))
        --who.mark;
    const auto& m = marks[size_t (who.mark)];
    const double shape = std::exp2 (std::clamp (double (get (Vocal::formant)) + v.formant + who.formant, -14.0, 14.0) / 12.0);
    double spacing = double (m.period) * toOut / shape;
    double level = 1.0;
    if (m.midi >= 0.0f)
    {
        const double root = s.root >= 0.0f ? double (s.root) : 60.0;
        const double sung = double (m.midi) - root;
        const double even = std::round (double (m.steady) - root);
        const double tune = s.root >= 0.0f ? double (get (Vocal::tune)) : 0.0;
        const double out = v.note + bend + who.detune + sung + tune * (even - sung);
        const double natural = double (m.period) * toOut;
        spacing = std::clamp (fs / toHz (out), 0.2 * natural, 6.0 * natural);
        level = std::sqrt (spacing * shape / natural);
    }
    const double left = (double (s.end) - who.position) / (0.012 * kit->rate);
    level *= std::clamp (left, 0.0, 1.0);
    for (auto& g : who.grains)
        if (! g.active)
        {
            g.active = true;
            g.centre = m.at;
            g.step = shape / toOut;
            g.half = double (m.period);
            g.place = -g.half - who.untilNext * g.step;
            g.gain = float (level);
            break;
        }
    who.untilNext += spacing;
    who.position += who.direction * pace (s) * spacing / toOut;
    if (v.loops && ! v.released && get (Vocal::whole) < 0.5f)
    {
        if (who.direction > 0.0 && who.position >= s.loopEnd)
            who.direction = -1.0;
        else if (who.direction < 0.0 && who.position <= s.loopStart)
            who.direction = 1.0;
    }
    else if (who.direction < 0.0 && (get (Vocal::whole) > 0.5f || who.position <= s.start))
        who.direction = 1.0;
    if (who.position >= s.end)
        who.finished = true;
}

float VocalPlayer::readTape (Voice& v, Singer& who) noexcept
{
    const auto& s = kit->slices[size_t (v.slice)];
    const double root = s.root >= 0.0f ? double (s.root) : 60.0;
    const double shift = std::exp2 ((v.note + bend + who.detune - root) / 12.0) * pace (s);
    const auto& source = shift > 1.12 ? kit->soft : kit->audio;
    const auto index = int64_t (who.position);
    const float edge = float (std::clamp ((double (s.end) - who.position) / (0.008 * kit->rate), 0.0, 1.0));
    const float y = edge * interpolator.read (source.data() + VocalKit::padding, index, float (who.position - double (index)));
    who.position += shift * kit->rate / fs;
    if (who.position >= s.end)
        who.finished = true;
    return y;
}

void VocalPlayer::renderVoice (Voice& v, float* left, float* right, int numSamples) noexcept
{
    const bool tape = get (Vocal::tape) > 0.5f;
    const float attackStep = float (1.0 / (std::max (0.001, double (get (Vocal::attack))) * fs));
    const float* source = kit->audio.data() + VocalKit::padding;
    const double limit = double (kit->length());
    const float parting = float (1.0 / (partingSeconds * fs));
    for (int k = 0; k < v.singers; ++k)
        if (auto& who = v.singer[size_t (k)]; who.untouched && ! tape && ! isUntouched (v, who))
        {
            who.untouched = false;
            who.leaving = who.position;
            who.farewell = 1.0f;
            who.untilNext = 0.0;
        }
    for (int i = 0; i < numSamples; ++i)
    {
        if (v.remaining >= 0.0 && ! v.released && (v.remaining -= 1.0) < 0.0)
            fade (v, std::min (0.06, double (get (Vocal::release))));
        if (v.released)
            v.envelope -= v.releaseStep;
        else
            v.envelope = std::min (1.0f, v.envelope + attackStep);
        if (v.envelope <= 0.0f)
        {
            v.active = false;
            return;
        }
        float l = 0.0f;
        float r = 0.0f;
        bool sounding = false;
        for (int k = 0; k < v.singers; ++k)
        {
            auto& who = v.singer[size_t (k)];
            if (who.wait > 0.0)
            {
                who.wait -= 1.0;
                sounding = true;
                continue;
            }
            float y = 0.0f;
            if (tape || who.untouched)
            {
                if (! who.finished)
                {
                    y = readTape (v, who);
                    sounding = true;
                }
            }
            else
            {
                if (! who.finished)
                {
                    who.untilNext -= 1.0;
                    for (int guard = 0; guard < 4 && who.untilNext <= 0.0 && ! who.finished; ++guard)
                        layGrain (v, who);
                    sounding = true;
                }
                for (auto& g : who.grains)
                {
                    if (! g.active)
                        continue;
                    sounding = true;
                    const double at = g.centre + g.place;
                    if (at >= 1.0 && at < limit - 2.0)
                    {
                        const auto index = int64_t (at);
                        const float t = float (at - double (index));
                        const float* x = source + index;
                        const float c1 = 0.5f * (x[1] - x[-1]);
                        const float c2 = x[-1] - 2.5f * x[0] + 2.0f * x[1] - 0.5f * x[2];
                        const float c3 = 0.5f * (x[2] - x[-1]) + 1.5f * (x[0] - x[1]);
                        const float turn = float (g.place / g.half);
                        const float window = 0.5f + 0.5f * std::cos (float (M_PI) * std::clamp (turn, -1.0f, 1.0f));
                        y += g.gain * window * (((c3 * t + c2) * t + c1) * t + x[0]);
                    }
                    g.place += g.step;
                    g.active = g.place < g.half;
                }
                if (who.farewell > 0.0f)
                {
                    const auto index = int64_t (who.leaving);
                    if (who.leaving < limit)
                        y += who.farewell * interpolator.read (source, index, float (who.leaving - double (index)));
                    who.leaving += kit->rate / fs;
                    who.farewell -= parting;
                }
            }
            l += who.left * y;
            r += who.right * y;
        }
        if (! sounding)
        {
            v.active = false;
            return;
        }
        const float gain = v.gain * v.envelope;
        left[i] += gain * l;
        right[i] += gain * r;
    }
}

void VocalPlayer::refreshPattern() noexcept
{
    const std::array<int, 4> asked { int (std::lround (get (Vocal::slice))) / bankSize, int (std::lround (get (Vocal::seed))), int (std::lround (get (Vocal::key))),
                                     int (std::lround (get (Vocal::scale))) };
    const float busy = get (Vocal::density);
    if (patternKit == kit && asked == patternFor && std::abs (busy - patternDensity) < 1.0e-6f)
        return;
    pattern = makeChop (*kit, asked[0], asked[1], busy, asked[2], asked[3]);
    patternFor = asked;
    patternDensity = busy;
    patternKit = kit;
}

void VocalPlayer::runPattern (int numSamples) noexcept
{
    refreshPattern();
    if (pattern.count == 0)
        return;
    const double perSample = tempo / 60.0 / fs;
    const double beat = rolling ? songBeat : patternBeat;
    const double from = 4.0 * beat;
    const double to = 4.0 * (beat + perSample * numSamples);
    const double swing = get (Vocal::swing);
    const auto timeOf = [swing] (int64_t step) { return double (step) + (step % 2 != 0 ? swing : 0.0); };
    if (! patternRuns || std::abs (from - patternPlace) > sameMoment)
    {
        patternStep = int64_t (std::floor (from)) - 1;
        while (timeOf (patternStep) < from - lateStart)
            ++patternStep;
    }
    for (; timeOf (patternStep) < to - rounding; ++patternStep)
    {
        const auto place = int ((patternStep % chopSteps + chopSteps) % chopSteps);
        for (int i = 0; i < pattern.count; ++i)
            if (const auto& s = pattern.steps[size_t (i)]; s.start == place)
                sing (-1, s.slice, double (s.note) + held[size_t (heldCount - 1)] - 60, double (s.formant), s.level, double (s.length) * 15.0 / tempo, true);
    }
    patternRuns = true;
    patternPlace = to;
    patternBeat += perSample * numSamples;
    stepPlaying.store (float (from - chopSteps * std::floor (from / chopSteps)), std::memory_order_relaxed);
}

bool VocalPlayer::process (float* left, float* right, int numSamples, const MidiEvent* events, int numEvents) noexcept
{
    std::fill (left, left + numSamples, 0.0f);
    std::fill (right, right + numSamples, 0.0f);
    if (const auto* latest = pending.load(); latest != kit)
    {
        for (auto& v : voices)
            fade (v, chokeSeconds);
        if (std::none_of (voices.begin(), voices.end(), [] (const Voice& v) { return v.active; }))
        {
            stopPattern();
            patternKit = nullptr;
            kit = latest;
            inUse.store (latest);
        }
    }
    bend = wheel * double (bendRange);
    if (const int slice = wanted.exchange (-1); slice >= 0 && kit != nullptr && slice < int (kit->slices.size()))
    {
        const auto& s = kit->slices[size_t (slice)];
        sing (auditionKey, slice, s.root >= 0.0f ? std::round (double (s.root)) : 60.0, 0.0, 0.8f, double (s.end - s.start) / kit->rate / pace (s) + 0.1, true);
    }
    bool sounded = false;
    const bool chopping = get (Vocal::mode) > 1.5f;
    int next = 0;
    int at = 0;
    while (at < numSamples)
    {
        while (next < numEvents && events[next].sample <= at)
            handle (events[next++]);
        int end = std::min (numSamples, (at / controlBlock + 1) * controlBlock);
        if (next < numEvents)
            end = std::min (end, std::max (at + 1, events[next].sample));
        const int count = end - at;
        if (kit != nullptr && ! kit->slices.empty())
        {
            if (chopping && heldCount > 0)
                runPattern (count);
            for (auto& v : voices)
                if (v.active)
                {
                    renderVoice (v, left + at, right + at, count);
                    sounded = true;
                }
        }
        songBeat += tempo / 60.0 / fs * count;
        at = end;
    }
    while (next < numEvents)
        handle (events[next++]);

    const float goal = std::pow (10.0f, get (Vocal::level) / 20.0f);
    const double turn = 1.0 - std::exp (-2.0 * M_PI * 75.0 / fs);
    for (int i = 0; i < numSamples; ++i)
    {
        levelNow += 0.002f * (goal - levelNow);
        for (int c = 0; c < 2; ++c)
        {
            auto& state = lowCut[size_t (c)];
            float& x = c == 0 ? left[i] : right[i];
            double y = double (x);
            for (auto& s : state)
            {
                s += turn * (y - s);
                y -= s;
            }
            x = levelNow * float (y);
        }
    }

    const Voice* newest = nullptr;
    for (const auto& v : voices)
        if (v.active && (newest == nullptr || v.order > newest->order))
            newest = &v;
    slicePlaying.store (newest != nullptr ? newest->slice : -1, std::memory_order_relaxed);
    if (newest != nullptr)
        placePlaying.store (float (newest->singer[0].position), std::memory_order_relaxed);
    return sounded;
}
}
