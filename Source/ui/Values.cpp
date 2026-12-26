#include "Values.h"
#include "Names.h"
#include <cmath>

namespace ui
{
namespace
{
    juce::String signedText(double v, int decimals)
    {
        const double unit = std::pow(10.0, decimals), rounded = std::round(v * unit) / unit;
        if (juce::exactlyEqual(rounded, 0.0)) return juce::String(0.0, decimals);
        return (rounded > 0.0 ? "+" : "") + juce::String(rounded, decimals);
    }

    // "-6,5 dB" and "+3 st" are numbers with something around them.
    std::optional<double> number(juce::String text)
    {
        text = text.replaceCharacter(',', '.').replaceCharacter((juce::juce_wchar)0x2212, '-').retainCharacters("0123456789.-");
        if (!text.containsAnyOf("0123456789")) return {};
        return text.getDoubleValue();
    }

    juce::String timeText(double seconds)
    {
        return seconds < 0.99995 ? juce::String(1000.0 * seconds, 1) + " ms" : juce::String(seconds, 3) + " s";
    }

    juce::String shortTimeText(double seconds)
    {
        if (seconds >= 0.9995) return juce::String(seconds, 2) + " s";
        const double ms = 1000.0 * seconds;
        return (ms < 9.95 ? juce::String(ms, 1) : juce::String(juce::roundToInt(ms))) + " ms";
    }

    std::optional<double> time(const juce::String& typed) // a large number without a unit means milliseconds
    {
        const auto n = number(typed);
        const bool ms = typed.containsIgnoreCase("ms") || (n && !typed.containsIgnoreCase("s") && *n >= 10.0);
        return n ? std::optional(ms ? *n / 1000.0 : *n) : n;
    }

    std::optional<double> note(const juce::String& typed) // "C3", "f#2", "Bb1" or a MIDI number
    {
        const auto text = typed.trim().toLowerCase();
        const int letter = juce::String("c d ef g a bh").indexOfChar(text[0]);
        if (text.isEmpty() || text[0] == ' ' || letter < 0) return number(text);
        const int key = letter == 12 ? 11 : letter; // H is the German B
        auto rest = text.substring(1);
        int shift = 0;
        if (rest.startsWithChar('#')) shift = 1; else if (rest.startsWithChar('b')) shift = -1;
        if (shift != 0) rest = rest.substring(1);
        if (rest.isEmpty() || !rest.containsOnly("-0123456789")) return {};
        return 12 * (rest.getIntValue() + 1) + key + shift;
    }
}

juce::String nameOf(Value v)
{
    switch (v)
    {
        case Value::level:        return "Level";
        case Value::pan:          return "Pan";
        case Value::pitch:        return "Pitch";
        case Value::velocity:     return "Velocity";
        case Value::attack:       return "Attack";
        case Value::decay:        return "Decay";
        case Value::sustain:      return "Sustain";
        case Value::release:      return "Release";
        case Value::cutoff:       return "Cutoff";
        case Value::resonance:    return "Resonance";
        case Value::crossfade:    return "Loop crossfade";
        case Value::start:        return "Start";
        case Value::end:          return "End";
        case Value::loopStart:    return "Loop start";
        case Value::loopEnd:      return "Loop end";
        case Value::bend:         return "Pitch bend range";
        case Value::voices:       return "Voices";
        case Value::output:       return "Output";
        case Value::choke:        return "Choke group";
        case Value::robin:        return "Round robin group";
        case Value::filterAttack:   return "Cutoff attack";
        case Value::filterDecay:    return "Cutoff decay";
        case Value::filterSustain:  return "Cutoff sustain";
        case Value::filterRelease:  return "Cutoff release";
        case Value::filterAmount:   return "Cutoff envelope amount";
        case Value::filterVelocity: return "Velocity to cutoff envelope";
        case Value::softSkip:     return "Soft notes skip";
        case Value::velocityCurve: return "Velocity curve";
        case Value::lowKey:       return "Lowest key";
        case Value::highKey:      return "Highest key";
        case Value::root:         return "Root key";
        case Value::lowVelocity:  return "Lowest velocity";
        case Value::highVelocity: return "Highest velocity";
        case Value::count:        break;
    }
    return {};
}

juce::String textOf(const Sounds& sounds, int slot, Value v) { return textOf(v, sounds.get(slot, v), isTime(v) ? sounds.secondsOf(slot, v) : 1.0); }

juce::String textOf(Value v, double x, double seconds)
{
    const auto whole = juce::String(juce::roundToInt(x));
    switch (v)
    {
        case Value::level:   return x < 0.001 ? "-" + juce::String::charToString(0x221e) + " dB" : signedText(20.0 * std::log10(x), 1) + " dB";
        case Value::pan:     { const int n = juce::roundToInt(100.0 * x); return n == 0 ? "Centre" : (n < 0 ? "L " : "R ") + juce::String(std::abs(n)); }
        case Value::pitch:   return signedText(x, std::abs(x - std::round(x)) < 0.005 ? 0 : 2) + " st";
        case Value::velocity:
        case Value::filterSustain:
        case Value::filterVelocity:
        case Value::sustain: return juce::String(juce::roundToInt(100.0 * x)) + " %";
        case Value::filterAmount: return std::abs(x) < 0.005 ? juce::String("Off") : signedText(x, std::abs(10.0 * x - std::round(10.0 * x)) < 0.05 ? 1 : 2) + " oct";
        case Value::bend:    return x <= 0.0 ? juce::String("Off") : juce::String::charToString(0x00b1) + juce::String(std::round(x * 100.0) / 100.0) + " st";
        case Value::choke:
        case Value::robin:   return x < 1.0 ? juce::String("Off") : whole;
        case Value::lowKey:
        case Value::highKey:
        case Value::root:    return noteName(juce::roundToInt(x));
        case Value::crossfade: return juce::String(x, x < 9.95 ? 1 : 0) + " ms";
        case Value::start:
        case Value::end:
        case Value::loopStart:
        case Value::loopEnd: return seconds > 0.0 ? timeText(x * seconds) : juce::String::charToString(0x2013);
        case Value::softSkip: return x <= 0.0 ? juce::String("Off") : seconds > 0.0 ? shortTimeText(x * seconds) : juce::String::charToString(0x2013);
        case Value::velocityCurve: return x < 0.5 ? "Linear" : x < 1.5 ? "Soft" : "Hard";
        case Value::voices:
        case Value::output:
        case Value::lowVelocity:
        case Value::highVelocity: return whole;
        case Value::attack:
        case Value::decay:
        case Value::filterAttack:
        case Value::filterDecay:
        case Value::filterRelease:
        case Value::release: return shortTimeText(x);
        case Value::cutoff:  return x < 999.5 ? whole + " Hz" : juce::String(x / 1000.0, x < 9995.0 ? 2 : 1) + " kHz";
        case Value::resonance:
        case Value::count: break;
    }
    return juce::String(x, 2);
}

std::optional<double> fromText(Value v, const juce::String& typed)
{
    const auto n = number(typed);
    switch (v)
    {
        case Value::level:
            if (typed.containsIgnoreCase("inf") || typed.containsChar((juce::juce_wchar)0x221e)) return 0.0;
            return n ? std::optional(std::pow(10.0, *n / 20.0)) : n;
        case Value::pan: // "L 30", "30 L", "-30" or "30"
            if (typed.trim().startsWithIgnoreCase("c")) return 0.0;
            return n ? std::optional((typed.containsAnyOf("lL") ? -std::abs(*n) : *n) / 100.0) : n;
        case Value::velocity:
        case Value::filterSustain:
        case Value::filterVelocity:
        case Value::sustain: return n ? std::optional(*n / 100.0) : n;
        case Value::cutoff:  return n ? std::optional(typed.containsIgnoreCase("k") ? *n * 1000.0 : *n) : n;
        case Value::attack:
        case Value::decay:
        case Value::release:
        case Value::filterAttack:
        case Value::filterDecay:
        case Value::filterRelease:
        case Value::start:
        case Value::end:
        case Value::loopStart:
        case Value::loopEnd: return time(typed);
        case Value::softSkip: return typed.trim().equalsIgnoreCase("off") ? 0.0 : time(typed);
        case Value::filterAmount:
        case Value::bend:
        case Value::choke:
        case Value::robin:   return typed.trim().equalsIgnoreCase("off") ? 0.0 : n;
        case Value::lowKey:
        case Value::highKey:
        case Value::root:    return note(typed);
        default:             return n;
    }
}

bool isTwoSided(Value v) { return v == Value::pan || v == Value::pitch || v == Value::velocity || v == Value::filterAmount; }

juce::Range<float> barOf(Value v, double value)
{
    const float at = (float)rangeOf(v).toTravel(value);
    return isTwoSided(v) ? juce::Range<float>::between(0.5f, at) : juce::Range<float>(0.0f, at);
}

double wheelStep(Value v, bool fine)
{
    const auto& range = rangeOf(v);
    if (range.whole) return 1.0 / (range.high - range.low);
    if (v == Value::pitch) return (fine ? 0.01 : 1.0) / (range.high - range.low);
    if (v == Value::filterAmount) return (fine ? 0.01 : 0.2) / (range.high - range.low);
    return fine ? 0.002 : 0.02;
}
}
