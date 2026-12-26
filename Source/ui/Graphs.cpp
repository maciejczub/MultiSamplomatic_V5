#include "Graphs.h"
#include "Controls.h"
#include <cmath>

namespace ui
{
Graph::Graph(Sounds& s, const juce::String& name) : sounds(s)
{
    setName(name);
    setTitle(name);
    setMouseClickGrabsKeyboardFocus(false);
}

void Graph::mouseMove(const juce::MouseEvent& e)
{
    const auto now = gripAt(e.position);
    if (now == grip) return;
    grip = now;
    setMouseCursor(!grip ? juce::MouseCursor::NormalCursor : grip.across && grip.up ? juce::MouseCursor::UpDownLeftRightResizeCursor
                   : grip.across ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::UpDownResizeCursor);
    repaint();
}

void Graph::mouseExit(const juce::MouseEvent&)
{
    if (held || !grip) return;
    grip = {};
    repaint();
}

void Graph::mouseDown(const juce::MouseEvent& e)
{
    if (held || sounds.focused() < 0) return;
    giveKeysToWindow(this);
    if (e.mods.isRightButtonDown()) { if (onRightClick) onRightClick(); return; }
    if (!e.mods.isLeftButtonDown()) return;
    mouseMove(e);
    if (!grip) return;
    if (e.mods.isCtrlDown())
    {
        std::vector<Value> values;
        for (const auto& v : { grip.across, grip.up }) if (v) values.push_back(*v);
        sounds.reset(values, sounds.selected());
        if (onChange) onChange();
        return;
    }
    held = true; begun = false;
    pressedAt = last = e.position;
}

void Graph::move(double across, double up, bool fine)
{
    if (!std::exchange(begun, true))
    {
        if (grip.across) sounds.beginDrag(*grip.across, sounds.selected(), sounds.focused(), grip.up);
        else sounds.beginDrag(*grip.up, sounds.selected(), sounds.focused());
    }
    if (grip.across) sounds.drag(across, fine, up); else sounds.drag(up, fine);
    if (onChange) onChange();
}

void Graph::mouseDrag(const juce::MouseEvent& e)
{
    if (!held || (!begun && e.position.getDistanceFrom(pressedAt) < 3.0f)) return;
    const auto moved = e.position - last;
    last = e.position;
    const auto whole = travelOf(grip);
    const double k = e.mods.isShiftDown() ? 0.1 : 1.0;
    move(k * moved.x / juce::jmax(1.0f, whole.x), -k * moved.y / juce::jmax(1.0f, whole.y), e.mods.isShiftDown());
}

void Graph::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (!held || !grip.up || juce::exactlyEqual(wheel.deltaY, 0.0f)) return;
    const bool fine = e.mods.isShiftDown();
    move(0.0, (wheel.deltaY > 0.0f ? 0.02 : -0.02) * (fine ? 0.1 : 1.0), fine);
}

void Graph::mouseUp(const juce::MouseEvent& e)
{
    if (!std::exchange(held, false)) return;
    if (begun) sounds.endDrag();
    if (contains(e.getPosition())) mouseMove(e); else mouseExit(e);
}

bool Graph::cancel()
{
    if (!std::exchange(held, false)) return false;
    if (begun) sounds.cancelDrag();
    if (onChange) onChange();
    return true;
}

std::optional<Value> Graph::valueInUse() const
{
    if (!held || !begun) return {};
    return grip.across ? grip.across : grip.up;
}

void Graph::fillAndStroke(juce::Graphics& g, const juce::Path& curve, float left, float right, float bottom, juce::Colour colour) const
{
    auto area = curve;
    area.lineTo(right, bottom); area.lineTo(left, bottom);
    area.closeSubPath();
    g.setGradientFill(juce::ColourGradient::vertical(colour.withAlpha(0.33f), 0.0f, colour.withAlpha(0.03f), (float)getHeight()));
    g.fillPath(area);
    g.setColour(colour);
    g.strokePath(curve, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void Graph::drawPoint(juce::Graphics& g, juce::Point<float> at, float size, bool lit, juce::Colour colour)
{
    if (lit) { g.setColour(colour.withAlpha(0.25f)); g.fillEllipse(juce::Rectangle<float>(size + 8.0f, size + 8.0f).withCentre(at)); }
    g.setColour(colour);
    g.fillEllipse(juce::Rectangle<float>(size, size).withCentre(at));
}

//==============================================================================
namespace
{
    // Shares of the width: each time has its own, so that a short one can still be seen and dragged.
    constexpr float side = 8.0f, attackShare = 0.26f, decayShare = 0.30f, releaseShare = 0.30f, keyUpAt = 0.68f, least = 4.0f;
}

EnvelopeGraph::EnvelopeGraph(Sounds& s, Kind k) : Graph(s, k == Kind::level ? "Envelope graph" : "Cutoff envelope graph"), kind(k),
    parts(k == Kind::level ? std::array { Value::attack, Value::decay, Value::sustain, Value::release }
                           : std::array { Value::filterAttack, Value::filterDecay, Value::filterSustain, Value::filterRelease }) {}

void EnvelopeGraph::update()
{
    if (sounds.focused() < 0) return;
    auto now = look;
    for (size_t i = 0; i < now.size(); ++i) now[i] = rangeOf(parts[i]).toTravel(sounds.get(sounds.focused(), parts[i]));
    const bool used = kind == Kind::level || (sounds.filterOn(sounds.focused()) && !juce::exactlyEqual(sounds.get(sounds.focused(), Value::filterAmount), 0.0));
    if (now == look && used == inUse) return;
    look = now; inUse = used;
    repaint();
}

EnvelopeGraph::Points EnvelopeGraph::points() const
{
    const float width = (float)getWidth() - 2.0f * side, top = 12.0f, bottom = (float)getHeight() - 10.0f;
    Points p;
    p.start = { side, bottom };
    p.attack = { side + least + (float)look[0] * attackShare * width, top };
    p.decay = { p.attack.x + least + (float)look[1] * decayShare * width, bottom - (float)look[2] * (bottom - top) };
    p.release = { side + keyUpAt * width, p.decay.y };
    p.end = { p.release.x + least + (float)look[3] * releaseShare * width, bottom };
    return p;
}

Graph::Grip EnvelopeGraph::gripAt(juce::Point<float> at) const
{
    const auto p = points();
    const std::pair<juce::Point<float>, Grip> places[] { { p.attack, { parts[0], {} } }, { p.decay, { parts[1], parts[2] } }, { p.end, { parts[3], {} } } };
    float nearest = 14.0f;
    Grip found;
    for (const auto& [place, what] : places)
        if (const float distance = at.getDistanceFrom(place); distance < nearest) { nearest = distance; found = what; }
    if (!found && at.x > p.decay.x && at.x < p.release.x && std::abs(at.y - p.decay.y) < 8.0f) found = { {}, parts[2] };
    return found;
}

juce::Point<float> EnvelopeGraph::travelOf(Grip g) const
{
    const float width = (float)getWidth() - 2.0f * side;
    return { width * (g.across == parts[0] ? attackShare : g.across == parts[3] ? releaseShare : decayShare), (float)getHeight() - 22.0f };
}

juce::String EnvelopeGraph::hintFor(Grip g) const
{
    const juce::String how = ". Shift is fine, Ctrl-click resets";
    const bool level = kind == Kind::level;
    if (g.across == parts[0]) return (level ? "Attack: time to reach full level" : "Attack: time to reach the full amount") + how;
    if (g.across == parts[1]) return "Drag: decay and sustain" + how;
    if (g.across == parts[3]) return (level ? "Release: time to fade after the key" : "Release: time to return to the cutoff after the key") + how;
    if (g.up) return (level ? "Sustain: the level while the key stays down" : "Sustain: the part of the amount that stays while the key is down") + how;
    return level ? "Level over time. Drag the points" : "Movement of the cutoff over time. Drag the points";
}

void EnvelopeGraph::paint(juce::Graphics& g)
{
    juce::Path frame;
    frame.addRoundedRectangle(getLocalBounds().toFloat(), 6.0f);
    g.reduceClipRegion(frame);
    g.fillAll(colours::well);
    const auto p = points();
    g.setColour(juce::Colours::white.withAlpha(0.18f));
    for (float y = 4.0f; y < (float)getHeight(); y += 5.0f) g.fillRect(p.release.x, y, 1.0f, 2.0f);
    g.setColour(colours::textDim); g.setFont(font(11.0f));
    g.drawText("key up", juce::Rectangle<float>(p.release.x - 64.0f, p.release.y > (float)getHeight() - 26.0f ? 4.0f : (float)getHeight() - 20.0f, 60.0f, 14.0f), juce::Justification::centredRight, false);
    juce::Path curve; // straight, as the engine plays it
    curve.startNewSubPath(p.start);
    for (const auto& to : { p.attack, p.decay, p.release, p.end }) curve.lineTo(to);
    const auto dots = inUse ? colours::text : colours::textDim;
    fillAndStroke(g, curve, p.start.x, p.end.x, p.start.y, inUse ? colours::accent : colours::textDim);
    drawPoint(g, p.attack, 10.0f, grip.across == parts[0], dots);
    drawPoint(g, p.decay, 10.0f, grip.up.has_value(), dots);
    drawPoint(g, p.end, 10.0f, grip.across == parts[3], dots);
}

//==============================================================================
FilterGraph::FilterGraph(Processor& p, Sounds& s) : Graph(s, "Filter graph"), processor(p) {}

void FilterGraph::update()
{
    const int slot = sounds.focused();
    if (slot < 0) return;
    const double rate = processor.getSampleRate();
    const Look now { sounds.get(slot, Value::cutoff), sounds.get(slot, Value::resonance), rate > 0.0 ? rate : 48000.0, sounds.filterType(slot), sounds.filterOn(slot) };
    if (now == look) return;
    look = now;
    repaint();
}

double FilterGraph::decibels(double frequency) const
{
    // The second-order filters of the engine, whose frequencies are bent towards half the sample rate.
    const auto bent = [this](double f) { return std::tan(juce::MathConstants<double>::pi * juce::jmin(f / look.rate, 0.4999)); };
    const double r = bent(frequency) / bent(juce::jmin(look.cutoff, 0.45 * look.rate));
    const double pass = 1.0 - r * r, width = r / look.resonance;
    const double top[] { 1.0, r * r, width, std::abs(pass) };
    return 20.0 * std::log10(juce::jmax(1.0e-4, top[look.type] / std::hypot(pass, width)));
}

juce::String FilterGraph::hintFor(Grip) const
{
    return "Drag: cutoff and resonance. Shift is fine, Ctrl-click resets, right-click for MIDI";
}

void FilterGraph::paint(juce::Graphics& g)
{
    juce::Path frame;
    frame.addRoundedRectangle(getLocalBounds().toFloat(), 6.0f);
    g.reduceClipRegion(frame);
    g.fillAll(colours::well);
    const float width = (float)getWidth(), height = (float)getHeight();
    const auto& range = rangeOf(Value::cutoff);
    const auto yOf = [height](double dB) { return height * (float)((18.0 - dB) / 54.0); };
    const auto faint = juce::Colours::white.withAlpha(0.06f);
    g.setFont(font(11.0f));
    for (const auto& [frequency, text] : { std::pair(100.0, "100"), std::pair(1000.0, "1k"), std::pair(10000.0, "10k") })
    {
        const float x = (float)range.toTravel(frequency) * width;
        g.setColour(faint); g.fillRect(x, 0.0f, 1.0f, height);
        g.setColour(colours::textDim); const bool after = x + 30.0f < width; // the last one may have no room on its right
        g.drawText(text, juce::Rectangle<float>(after ? x + 4.0f : x - 44.0f, height - 18.0f, 40.0f, 14.0f), after ? juce::Justification::centredLeft : juce::Justification::centredRight, false);
    }
    g.setColour(faint); g.fillRect(0.0f, yOf(0.0), width, 1.0f);
    juce::Path curve;
    const auto at = [&](float x) { return juce::Point<float>(x, yOf(decibels(range.fromTravel(x / width)))); };
    curve.startNewSubPath(at(-2.0f));
    for (float x = -0.5f; x <= width + 2.0f; x += 1.5f) curve.lineTo(at(x));
    fillAndStroke(g, curve, -2.0f, width + 2.0f, height + 2.0f, look.on ? colours::accent : colours::textDim);
    const juce::Point<float> point { (float)range.toTravel(look.cutoff) * width, height - edge - (float)rangeOf(Value::resonance).toTravel(look.resonance) * (height - 2.0f * edge) };
    drawPoint(g, point, 12.0f, (bool)grip, look.on ? colours::text : colours::textDim);
}
}
