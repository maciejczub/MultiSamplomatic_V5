#include "SoundValue.h"
#include "Names.h"
#include <cmath>

namespace ui
{
namespace
{
    constexpr float textSize = 13.0f, labelSize = 12.5f;
    constexpr float halfTurn = 0.75f * juce::MathConstants<float>::pi; // from the middle to either end
}

SoundValue::SoundValue(Sounds& s, Value v, Style st, const juce::String& l) : value(v), sounds(s), style(st), label(l)
{
    setName(nameOf(v));
    setTitle(nameOf(v));
    setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
    setMouseClickGrabsKeyboardFocus(false);
}

void SoundValue::setLabel(const juce::String& text)
{
    if (label == text) return;
    label = text; width = 0;
    repaint();
}

void SoundValue::update()
{
    if (sounds.focused() < 0) return;
    Look now;
    const bool position = isPosition(value); // of files with different lengths: compared as times
    double lowestTime = 1.0e9, highestTime = 0.0;
    now.value = now.lowest = now.highest = sounds.get(sounds.focused(), value);
    for (int i = 0; i < Processor::numSlots; ++i)
        if (sounds.isSelected(i))
        {
            const double x = sounds.get(i, value);
            now.lowest = juce::jmin(now.lowest, x);
            now.highest = juce::jmax(now.highest, x);
            if (!position) continue;
            lowestTime = juce::jmin(lowestTime, x * sounds.seconds(i));
            highestTime = juce::jmax(highestTime, x * sounds.seconds(i));
        }
    now.mixed = position ? highestTime - lowestTime > 0.00005 : now.highest - now.lowest > 1.0e-6;
    now.initial = (position ? now.highest - now.lowest < 1.0e-6 : !now.mixed) && std::abs(now.value - rangeOf(value).initial) < 1.0e-6;
    // Of several zones the outer limits say more than the word.
    const bool lower = value == Value::lowKey || value == Value::lowVelocity, upper = value == Value::highKey || value == Value::highVelocity;
    now.text = lower ? textOf(value, now.lowest) : upper ? textOf(value, now.highest) : now.mixed ? juce::String("Mixed") : textOf(sounds, sounds.focused(), value);
    if (now == look) return;
    if (now.text != look.text) width = 0;
    look = now;
    repaint();
}

int SoundValue::idealWidth() const
{
    if (width > 0) return width; // measuring text is slow, and this is asked at every refresh
    // These change their length with every step of a drag; the values next to them should not move along.
    const char* const usual = isPosition(value) ? "888.8 ms" : value == Value::cutoff ? "8.88 kHz" : value == Value::resonance ? "8.88" : value == Value::sustain || value == Value::filterSustain || value == Value::filterVelocity ? "88 %"
                              : value == Value::attack || value == Value::decay || value == Value::release || value == Value::filterAttack || value == Value::filterDecay || value == Value::filterRelease || value == Value::softSkip ? "888 ms"
                              : value == Value::filterAmount ? "+8.8 oct" : "";
    const float text = juce::jmax(textWidth(look.text, textSize), textWidth(usual, textSize));
    return width = (int)std::ceil((label.isEmpty() ? 0.0f : textWidth(label, labelSize) + 2.0f) + text) + 9;
}

//==============================================================================
int SoundValue::edge() const
{
    switch (value)
    {
        case Value::lowKey:       return Sounds::low;
        case Value::highKey:      return Sounds::high;
        case Value::lowVelocity:  return Sounds::bottom;
        case Value::highVelocity: return Sounds::top;
        case Value::root:         return Sounds::rootKey;
        default:                  return Sounds::none;
    }
}

void SoundValue::begin()
{
    if (std::exchange(begun, true)) return;
    steps = 0.0;
    valueAtStart = sounds.get(sounds.focused(), value);
    if (edge() != Sounds::none) sounds.beginZoneDrag(edge(), sounds.selected());
    else sounds.beginDrag(value, sounds.selected(), sounds.focused());
}

void SoundValue::move(double travel, bool fine)
{
    begin();
    if (edge() == Sounds::none) sounds.drag(travel, fine);
    else
    {
        const auto& range = rangeOf(value);
        steps += travel * (range.high - range.low);
        const int wanted = juce::roundToInt(steps);
        const bool keys = value != Value::lowVelocity && value != Value::highVelocity;
        sounds.dragZones(keys ? wanted : 0, keys ? 0 : wanted);
        // At a limit further movement does not count, so that the way back starts at once.
        const double done = sounds.get(sounds.focused(), value) - valueAtStart;
        if (std::abs(wanted) > std::abs(done)) steps = done;
    }
    changed();
}

void SoundValue::mouseDown(const juce::MouseEvent& e)
{
    if (e.mods.isRightButtonDown() && !held && !typing.isOpen() && onRightClick) { onRightClick(); return; }
    if (!e.mods.isLeftButtonDown() || typing.isOpen() || sounds.focused() < 0) return;
    giveKeysToWindow(this);
    if (onMenu) { onMenu(); return; }
    if (e.mods.isCtrlDown())
    {
        // Keys have no value to go back to.
        if (value != Value::lowKey && value != Value::highKey && value != Value::root) { sounds.reset(value, sounds.selected()); changed(); }
        return;
    }
    held = true; begun = false;
    pressedAt = last = e.position;
    repaint();
}

void SoundValue::mouseDrag(const juce::MouseEvent& e)
{
    if (!held || (!begun && e.position.getDistanceFrom(pressedAt) < 2.0f)) return;
    const auto moved = e.position - last;
    last = e.position;
    const auto& range = rangeOf(value);
    const double fullRange = range.whole ? juce::jlimit(200.0, 400.0, 4.0 * (range.high - range.low)) : 200.0; // pixels
    const bool fine = e.mods.isShiftDown();
    if (const float pixels = moved.x - moved.y; pixels != 0.0f) move(pixels / fullRange * (fine ? 0.1 : 1.0), fine);
}

void SoundValue::mouseUp(const juce::MouseEvent&)
{
    if (!std::exchange(held, false)) return;
    if (begun) sounds.endDrag();
    repaint();
}

void SoundValue::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (!held) { juce::Component::mouseWheelMove(e, wheel); return; }
    if (wheel.deltaY == 0.0f) return;
    const bool fine = e.mods.isShiftDown();
    const double step = wheelStep(value, fine);
    move(wheel.deltaY > 0.0f ? step : -step, fine);
}

void SoundValue::mouseDoubleClick(const juce::MouseEvent& e)
{
    if (!e.mods.isLeftButtonDown() || e.mods.isCtrlDown() || onMenu || typing.isOpen() || sounds.focused() < 0) return;
    held = false;
    auto area = getLocalBounds();
    if (style == Style::knob) area = area.removeFromBottom(20);
    else if (label.isNotEmpty()) area.removeFromLeft((int)textWidth(label, labelSize) + 2);
    // Meant for the sounds that are selected now, whatever is selected when the text is finished.
    typing.open(*this, area.withSizeKeepingCentre(juce::jmax(area.getWidth(), juce::jmin(getWidth(), 56)), area.getHeight()),
                look.mixed ? textOf(sounds, sounds.focused(), value) : look.text, look.mixed, [this, targets = sounds.selected()](const juce::String& text)
    {
        const auto x = fromText(value, text);
        if (!x) return;
        if (isTime(value)) sounds.setTime(value, *x, targets); else sounds.setAll(value, *x, targets);
        changed();
    });
}

bool SoundValue::cancel()
{
    if (!std::exchange(held, false)) return false;
    if (begun) sounds.cancelDrag();
    changed();
    repaint();
    return true;
}

//==============================================================================
void SoundValue::paint(juce::Graphics& g)
{
    if (style == Style::knob) { paintKnob(g); return; }
    auto area = getLocalBounds().toFloat();
    if (label.isNotEmpty())
    {
        g.setColour(colours::textDim); g.setFont(font(labelSize));
        g.drawText(label, area.removeFromLeft(textWidth(label, labelSize) + 2.0f), juce::Justification::centredLeft, false);
    }
    if (isMouseOverOrDragging()) { g.setColour(colours::strong); g.fillRoundedRectangle(area.withSizeKeepingCentre(area.getWidth(), 22.0f), 4.0f); }
    g.setColour(look.mixed && look.text == "Mixed" ? colours::textDim : look.initial ? colours::textSoft : colours::text);
    g.setFont(font(textSize));
    g.drawText(look.text, area, juce::Justification::centred, false);
}

void SoundValue::paintKnob(juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat();
    if (isMouseOverOrDragging()) { g.setColour(juce::Colours::white.withAlpha(0.04f)); g.fillRoundedRectangle(area, 8.0f); }
    const float knobSize = area.getHeight() < 80.0f ? 36.0f : 44.0f, radius = knobSize * 18.0f / 44.0f;
    const auto circle = juce::Rectangle<float>(knobSize, knobSize).withCentre({ area.getCentreX(), area.getY() + 2.0f + knobSize / 2 });
    const auto centre = circle.getCentre();
    const auto angle = [this](double v) { return halfTurn * (2.0f * (float)rangeOf(value).toTravel(v) - 1.0f); };
    const auto arc = [&](float from, float to, juce::Colour colour)
    {
        juce::Path p;
        p.addCentredArc(centre.x, centre.y, radius, radius, 0.0f, from, to, true);
        g.setColour(colour);
        g.strokePath(p, juce::PathStrokeType(3.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    };
    const float now = angle(look.value), zero = isTwoSided(value) ? 0.0f : -halfTurn;
    arc(-halfTurn, halfTurn, colours::strong);
    if (look.mixed) arc(angle(look.lowest), angle(look.highest), colours::accent.withAlpha(0.35f)); // where the others are
    if (std::abs(now - zero) > 0.01f) arc(juce::jmin(zero, now), juce::jmax(zero, now), colours::accent);
    g.setColour(colours::raised);
    g.fillEllipse(circle.withSizeKeepingCentre(1.45f * radius, 1.45f * radius));
    g.setColour(colours::text);
    g.drawLine({ centre.getPointOnCircumference(0.28f * radius, now), centre.getPointOnCircumference(0.61f * radius, now) }, 2.0f);

    auto texts = area.withTrimmedTop(knobSize + 1.0f);
    g.setColour(colours::textDim); g.setFont(font(12.0f));
    g.drawText(label, texts.removeFromTop(16.0f), juce::Justification::centred, false);
    g.setColour(look.mixed ? colours::textDim : colours::text); g.setFont(font(textSize));
    g.drawText(look.text, texts.removeFromTop(18.0f), juce::Justification::centred, false);
}
}
