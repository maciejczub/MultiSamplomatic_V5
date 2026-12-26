#include "Waveform.h"
#include "Controls.h"
#include "Names.h"
#include <algorithm>
#include <cmath>

namespace ui
{
Waveform::Waveform(Processor& p, Sounds& s) : processor(p), sounds(s)
{
    setName("Waveform");
    setMouseClickGrabsKeyboardFocus(false);
}

Waveform::Sample Waveform::sample() const
{
    return sounds.focused() < 0 ? Sample() : std::atomic_load(&processor.getSlot(sounds.focused()).sample);
}

//==============================================================================
void Waveform::update()
{
    const int slot = sounds.focused();
    if (slot < 0) return;
    Look now;
    now.sample = sample().get();
    now.start = sounds.get(slot, Value::start);
    now.end = sounds.get(slot, Value::end);
    now.loopStart = sounds.get(slot, Value::loopStart);
    now.loopEnd = sounds.get(slot, Value::loopEnd);
    if (const double skip = sounds.get(slot, Value::softSkip) * (now.end - now.start); skip > 0.0) now.softStart = processor.getSlot(slot).reverse.load() ? now.end - skip : now.start + skip;
    else now.softStart = -1.0;
    const auto mode = sounds.playMode(slot);
    now.looping = mode == PlayMode::loop || mode == PlayMode::loopThenTail;
    now.untilRelease = mode == PlayMode::loopThenTail;
    now.reversed = processor.getSlot(slot).reverse.load();
    if (now != look)
    {
        if (now.sample != look.sample) columns.clear();
        look = now;
        repaint();
    }
    chooseView();
    // While the sound plays, its lines move more often than the rest of the window.
    if (!isTimerRunning() && showPlaying()) startTimerHz(30);
}

bool Waveform::showPlaying()
{
    std::vector<PlayLine> now;
    if (const int slot = sounds.focused(); slot >= 0 && isShowing())
        for (int i = 0; i < Processor::maxVoices; ++i)
            if (const auto p = processor.playPosition(i); p.slot == slot)
                now.push_back({ p.place, std::round(xOf(p.place) * 2.0f) / 2.0f, p.released });
    // Only the narrow strips where a line was or will be are painted again.
    const auto refresh = [this](const std::vector<PlayLine>& lines, const std::vector<PlayLine>& others)
    {
        for (const auto& l : lines)
            if (l.x > -2.0f && l.x < (float)getWidth() + 2.0f
                && std::none_of(others.begin(), others.end(), [&](const PlayLine& o) { return juce::exactlyEqual(o.x, l.x) && o.released == l.released; }))
                repaint((int)std::floor(l.x) - 1, 0, 4, getHeight());
    };
    refresh(playLines, now);
    refresh(now, playLines);
    playLines = std::move(now);
    return !playLines.empty();
}

// The part last seen of this file, or always the trimmed part if the project says so.
void Waveform::chooseView()
{
    const auto path = processor.getSamplePath(sounds.focused());
    const auto revision = processor.waveformViewRevision.load();
    const bool changed = path != viewedPath || revision != viewRevision;
    if (!processor.waveformAutoZoom.load())
    {
        if (changed || std::exchange(automatic, false)) setView(processor.getWaveformView(path), false);
    }
    else
    {
        // Never while a marker is moving, also by its number.
        if (juce::ModifierKeys::getCurrentModifiersRealtime().isAnyMouseButtonDown()) return;
        const bool sameTrim = followed.sample == look.sample && juce::exactlyEqual(followed.start, look.start) && juce::exactlyEqual(followed.end, look.end);
        if (changed || !std::exchange(automatic, true) || !sameTrim)
        {
            followed = look;
            automatic = true;
            show(look.start, look.end);
        }
    }
    viewedPath = path;
    viewRevision = revision;
}

void Waveform::setView(View v, bool remember)
{
    const auto s = sample();
    const double narrowest = s ? juce::jmin(1.0, 32.0 / juce::jmax(1, s->audio.getNumSamples())) : 1.0;
    v.width = juce::jlimit(narrowest, 1.0, std::isfinite(v.width) ? v.width : 1.0);
    v.start = juce::jlimit(0.0, 1.0 - v.width, std::isfinite(v.start) ? v.start : 0.0);
    if (!juce::exactlyEqual(v.start, view.start) || !juce::exactlyEqual(v.width, view.width))
    {
        view = v;
        columns.clear();
        repaint();
    }
    if (remember && !processor.waveformAutoZoom.load()) processor.rememberWaveformView(processor.getSamplePath(sounds.focused()), view.start, view.width);
}

void Waveform::show(double from, double to)
{
    const double width = juce::jmin(1.0, (to - from) * 1.25);
    setView({ (from + to - width) / 2, width }, true);
}

//==============================================================================
void Waveform::measure(const Sample& s)
{
    if (measured.lock() != s)
    {
        measured = s;
        columns.clear();
        blocks.assign((size_t)(s->audio.getNumSamples() / blockSize), {});
        for (size_t i = 0; i < blocks.size(); ++i)
            for (int c = 0; c < s->audio.getNumChannels(); ++c)
            {
                const auto r = juce::FloatVectorOperations::findMinAndMax(s->audio.getReadPointer(c, (int)i * blockSize), blockSize);
                blocks[i] = c == 0 ? r : blocks[i].getUnionWith(r);
            }
    }
    const int width = getWidth(), length = s->audio.getNumSamples();
    if ((int)columns.size() == width) return;
    columns.resize((size_t)width);
    for (int x = 0; x < width; ++x)
    {
        const int from = juce::jlimit(0, length - 1, (int)((view.start + view.width * x / width) * length));
        const int to = juce::jlimit(from + 1, length, (int)((view.start + view.width * (x + 1) / width) * length));
        columns[(size_t)x] = peaks(from, to);
    }
}

juce::Range<float> Waveform::peaks(int from, int to) const
{
    const auto s = measured.lock();
    juce::Range<float> all;
    bool any = false;
    const auto add = [&](juce::Range<float> r) { all = any ? all.getUnionWith(r) : r; any = true; };
    const auto read = [&](int a, int b)
    {
        if (s && a < b) for (int c = 0; c < s->audio.getNumChannels(); ++c) add(juce::FloatVectorOperations::findMinAndMax(s->audio.getReadPointer(c, a), b - a));
    };
    const int firstBlock = (from + blockSize - 1) / blockSize, lastBlock = juce::jmin((int)blocks.size(), to / blockSize);
    if (firstBlock >= lastBlock) read(from, to);
    else
    {
        read(from, firstBlock * blockSize);
        for (int i = firstBlock; i < lastBlock; ++i) add(blocks[(size_t)i]);
        read(lastBlock * blockSize, to);
    }
    const auto drawable = [](float v) { return std::isfinite(v) ? juce::jlimit(-1.0f, 1.0f, v) : 0.0f; };
    return { drawable(all.getStart()), drawable(all.getEnd()) };
}

void Waveform::drawShape(juce::Graphics& g, float left, float right, juce::Colour colour) const
{
    const auto s = measured.lock();
    if (!s || right <= left) return;
    const juce::Graphics::ScopedSaveState saved(g);
    if (!g.reduceClipRegion(juce::Rectangle<float>(left, 0.0f, right - left, (float)getHeight()).getSmallestIntegerContainer())) return;
    g.setColour(colour);
    const float middle = waveHeight() / 2, scale = middle - 10.0f;
    const int length = s->audio.getNumSamples();
    const double visible = view.width * length;

    // A moving line repaints a few pixels at a time, so leave out what is not visible in them.
    const auto clip = g.getClipBounds();

    if (visible > 4.0 * getWidth())
    {
        juce::Path p;
        const int from = juce::jmax(0, clip.getX() - 2), to = juce::jmin((int)columns.size(), clip.getRight() + 3);
        if (from >= to) return;
        for (int x = from; x < to; ++x)
        {
            const float y = middle - columns[(size_t)x].getEnd() * scale - 0.6f;
            if (x == from) p.startNewSubPath((float)x, y); else p.lineTo((float)x, y);
        }
        for (int x = to; --x >= from;) p.lineTo((float)x, middle - columns[(size_t)x].getStart() * scale + 0.6f);
        p.closeSubPath();
        g.fillPath(p);
        return;
    }
    // Close enough for the samples themselves. They stand where trimming and snapping count them.
    const int first = juce::jlimit(0, length - 1, (int)std::floor((view.start + view.width * (clip.getX() - 4) / getWidth()) * length) - 1);
    const int end = juce::jlimit(first, length - 1, (int)std::ceil((view.start + view.width * (clip.getRight() + 4) / getWidth()) * length) + 1);
    const bool dots = getWidth() / visible >= 6.0;
    for (int c = 0; c < s->audio.getNumChannels(); ++c)
    {
        const float* data = s->audio.getReadPointer(c);
        const auto at = [&](int i) { return juce::Point<float>(xOf((double)i / length), middle - (std::isfinite(data[i]) ? juce::jlimit(-1.0f, 1.0f, data[i]) : 0.0f) * scale); };
        g.setColour(colour.withMultipliedAlpha(c == 0 ? 1.0f : 0.65f));
        juce::Path p;
        p.startNewSubPath(at(first));
        for (int i = first + 1; i <= end; ++i) p.lineTo(at(i));
        if (end == length - 1) p.lineTo({ xOf(1.0), at(end).y });
        g.strokePath(p, juce::PathStrokeType(1.3f));
        if (dots) for (int i = first; i <= end; ++i) g.fillEllipse(juce::Rectangle<float>(3.6f, 3.6f).withCentre(at(i)));
    }
}

void Waveform::paint(juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat();
    const float width = area.getWidth(), height = waveHeight();
    juce::Path frame;
    frame.addRoundedRectangle(area, 6.0f);
    g.reduceClipRegion(frame);
    g.fillAll(colours::well);
    const auto s = sample();
    if (!s) return;
    if (s->audio.getNumSamples() == 0 || s->audio.getNumChannels() == 0)
    {
        g.setColour(colours::red); g.setFont(font(13.0f));
        g.drawText("File not found. The settings are kept.", area, juce::Justification::centred, true);
        return;
    }
    measure(s);
    g.setColour(juce::Colours::white.withAlpha(0.04f));
    g.fillRect(0.0f, height / 2, width, 1.0f);

    const float start = xOf(look.start), end = xOf(look.end), loopLeft = xOf(look.loopStart), loopRight = xOf(look.loopEnd);
    const auto inside = [width](float x) { return juce::jlimit(0.0f, width, x); };
    const auto dim = juce::Colours::white.withAlpha(0.17f);
    drawShape(g, 0.0f, inside(start), dim);
    drawShape(g, inside(end), width, dim);
    if (look.looping) { g.setColour(colours::amber.withAlpha(0.11f)); g.fillRect(juce::Rectangle<float>::leftTopRightBottom(inside(loopLeft), 0.0f, inside(loopRight), height)); }
    drawShape(g, inside(start), inside(end), colours::accent);

    if (look.looping)
    {
        g.setColour(juce::Colours::white.withAlpha(0.04f));
        g.fillRect(0.0f, height, width, loopBar);
        const auto bar = juce::Rectangle<float>::leftTopRightBottom(juce::jmax(-10.0f, loopLeft), height + 2.0f, juce::jmin(width + 10.0f, loopRight), height + loopBar - 2.0f);
        g.setColour(colours::amber.withAlpha(0.53f));
        g.fillRoundedRectangle(bar, 4.0f);
        g.setColour(colours::amber);
        for (const float x : { loopLeft, loopRight })
        {
            if (x < -2.0f || x > width + 2.0f) continue;
            const bool left = juce::exactlyEqual(x, loopLeft);
            g.fillRoundedRectangle(left ? x : x - 4.0f, height + 2.0f, 4.0f, loopBar - 4.0f, 2.0f);
            g.fillRect(left ? x : x - 1.0f, 0.0f, 1.0f, height);
        }
        const auto text = look.untilRelease ? "Loop until release" : "Loop";
        const auto visibleBar = bar.getIntersection(area).reduced(8.0f, 0.0f);
        if (visibleBar.getWidth() > textWidth(text, 11.0f, true))
        {
            g.setColour(juce::Colour(0xff201703)); g.setFont(font(11.0f, true));
            g.drawText(text, visibleBar, juce::Justification::centred, false);
        }
    }
    if (look.softStart >= 0.0) // where the softest notes begin
    {
        g.setColour(colours::text.withAlpha(0.6f));
        for (float y = 3.0f; y < height; y += 6.0f) g.fillRect(xOf(look.softStart), y, 1.0f, 3.0f);
    }
    for (const auto& l : playLines)
    {
        g.setColour(juce::Colours::white.withAlpha(l.released ? 0.4f : 1.0f));
        g.fillRect(std::round(xOf(l.place) * 2.0f) / 2.0f, 0.0f, 1.5f, height);
    }
    for (const bool left : { true, false })
    {
        const float x = left ? start : end, inwards = left ? 1.0f : -1.0f;
        if (x < -1.0f || x > width + 1.0f) continue;
        g.setColour(colours::accent);
        g.fillRect(left ? x : x - 1.5f, 0.0f, 1.5f, height);
        juce::Path flag;
        flag.startNewSubPath(x, 0.0f); flag.lineTo(x + inwards * 11.0f, 0.0f); flag.lineTo(x + inwards * 11.0f, 8.0f); flag.lineTo(x, 16.0f);
        flag.closeSubPath();
        g.fillPath(flag);
    }
    if (view.width < 1.0) // which part of the file this is
    {
        g.setColour(juce::Colours::white.withAlpha(0.1f)); g.fillRect(0.0f, area.getBottom() - 3.0f, width, 3.0f);
        g.setColour(juce::Colours::white.withAlpha(0.47f));
        const float length = juce::jmax(6.0f, (float)view.width * width);
        g.fillRect(juce::jmin(width - length, (float)view.start * width), area.getBottom() - 3.0f, length, 3.0f);
    }
}

//==============================================================================
Value Waveform::valueOf(Part p)
{
    return p == Part::end ? Value::end : p == Part::loopStart || p == Part::loop ? Value::loopStart : p == Part::loopEnd ? Value::loopEnd : Value::start;
}

Waveform::Part Waveform::partAt(juce::Point<float> p) const
{
    const auto s = sample();
    if (!s || s->audio.getNumSamples() == 0) return Part::nothing;
    // Of two markers close to each other the nearer one, and at the same place the one on this side.
    const auto nearer = [&](double first, double second, float reach, Part a, Part b)
    {
        const float x = xOf(first), y = xOf(second), dx = std::abs(p.x - x), dy = std::abs(p.x - y);
        if (juce::jmin(dx, dy) > reach) return Part::nothing;
        return dx < dy || (juce::exactlyEqual(dx, dy) && p.x < x) ? a : b;
    };
    if (look.looping && p.y > waveHeight() - 4.0f)
    {
        const auto edge = nearer(look.loopStart, look.loopEnd, 9.0f, Part::loopStart, Part::loopEnd);
        if (edge != Part::nothing) return edge;
        if (p.x > xOf(look.loopStart) && p.x < xOf(look.loopEnd)) return Part::loop;
    }
    return nearer(look.start, look.end, 12.0f, Part::start, Part::end);
}

juce::String Waveform::getTooltip()
{
    switch (part)
    {
        case Part::start:     return look.reversed ? "Where the reversed sound ends. Shift is fine, Ctrl-click resets" : "Where the sound starts. Shift is fine, Ctrl-click resets";
        case Part::end:       return look.reversed ? "Where the reversed sound starts. Shift is fine, Ctrl-click resets" : "Where the sound ends. Shift is fine, Ctrl-click resets";
        case Part::loopStart: return "Loop start. Shift is fine, Ctrl-click resets";
        case Part::loopEnd:   return "Loop end. Shift is fine, Ctrl-click resets";
        case Part::loop:      return "Drag to move the whole loop";
        case Part::nothing:   break;
    }
    return "Wheel zooms, dragging scrolls, a double-click shows all. Right-click for more";
}

void Waveform::mouseMove(const juce::MouseEvent& e)
{
    part = partAt(e.position);
    setMouseCursor(part == Part::loop ? juce::MouseCursor::DraggingHandCursor
                   : part != Part::nothing ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
}

void Waveform::mouseDown(const juce::MouseEvent& e)
{
    if (gesture != Gesture::none || sounds.focused() < 0) return;
    giveKeysToWindow(this);
    update();
    mouseMove(e);
    pressedAt = last = e.position;
    moved = dragging = false;
    viewStartBefore = view.start;
    if (!e.mods.isLeftButtonDown() || part == Part::nothing) { gesture = Gesture::scroll; return; }
    if (e.mods.isCtrlDown())
    {
        if (part == Part::loop) return;
        SlotSet target;
        target.set((size_t)sounds.focused());
        sounds.reset(valueOf(part), target);
        if (onChange) onChange();
        return;
    }
    gesture = Gesture::edit;
}

void Waveform::mouseDrag(const juce::MouseEvent& e)
{
    if (gesture == Gesture::none || (!moved && e.position.getDistanceFrom(pressedAt) < 3.0f)) return;
    moved = true;
    const double distance = (double)(e.position.x - last.x) / juce::jmax(1, getWidth()) * view.width;
    last = e.position;
    if (gesture == Gesture::scroll) { setView({ viewStartBefore - (double)(e.position.x - pressedAt.x) / juce::jmax(1, getWidth()) * view.width, view.width }, false); return; }

    const int slot = sounds.focused();
    const auto value = valueOf(part);
    if (!std::exchange(dragging, true))
    {
        SlotSet target;
        target.set((size_t)slot);
        sounds.beginDrag(value, target, slot);
        position = part == Part::loop ? 0.0 : sounds.get(slot, value);
    }
    position += distance * (e.mods.isShiftDown() ? 0.1 : 1.0);
    if (part == Part::loop) sounds.dragLoop(position);
    else
    {
        position = sounds.limits(slot, value).clipValue(position); // the way back starts at once
        const auto s = sample();
        double snap = 0.0;
        if (s && processor.waveformSnapZero.load())
            snap = juce::jmin(s->sourceRate * 0.005, 6.0 * view.width * s->audio.getNumSamples() / juce::jmax(1, getWidth())); // 5 ms or 6 pixels
        sounds.dragTo(position, snap);
    }
    if (onChange) onChange();
}

void Waveform::mouseUp(const juce::MouseEvent& e)
{
    const auto finished = std::exchange(gesture, Gesture::none);
    if (finished == Gesture::edit && dragging) sounds.endDrag();
    if (finished == Gesture::scroll && moved) setView(view, true);
    else if (finished == Gesture::scroll && e.mods.isRightButtonDown()) showMenu(e.position);
    dragging = false;
    mouseMove(e);
}

void Waveform::mouseDoubleClick(const juce::MouseEvent& e)
{
    if (e.mods.isLeftButtonDown() && partAt(e.position) == Part::nothing) setView({}, true);
}

void Waveform::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (gesture != Gesture::none || sounds.focused() < 0) return;
    const bool sideways = e.mods.isShiftDown() || std::abs(wheel.deltaX) > std::abs(wheel.deltaY);
    const float delta = juce::approximatelyEqual(wheel.deltaX, 0.0f) ? wheel.deltaY : sideways ? wheel.deltaX : wheel.deltaY;
    if (juce::exactlyEqual(delta, 0.0f)) return;
    if (sideways) { setView({ view.start - delta * view.width * 0.5, view.width }, true); return; } // as on the map
    const auto s = sample();
    const double narrowest = s ? juce::jmin(1.0, 32.0 / juce::jmax(1, s->audio.getNumSamples())) : 1.0;
    const double width = juce::jlimit(narrowest, 1.0, view.width * std::pow(2.0, -(double)delta));
    setView({ view.start + (view.width - width) * juce::jlimit(0.0, 1.0, (double)e.position.x / juce::jmax(1, getWidth())), width }, true);
}

bool Waveform::cancel()
{
    if (std::exchange(gesture, Gesture::none) == Gesture::none) return false;
    if (std::exchange(dragging, false)) sounds.cancelDrag();
    if (onChange) onChange();
    return true;
}

void Waveform::showMenu(juce::Point<float> at)
{
    enum { all = 1, trimmed, loop, always, zero };
    juce::PopupMenu menu;
    menu.setLookAndFeel(&getLookAndFeel());
    menu.addItem(all, "Show the whole file");
    menu.addItem(trimmed, "Show start to end");
    menu.addItem(loop, "Show the loop", look.looping);
    menu.addSeparator();
    menu.addItem(always, "Always show start to end", true, processor.waveformAutoZoom.load());
    menu.addItem(zero, "Snap to zero crossings", true, processor.waveformSnapZero.load());
    const auto place = localPointToGlobal(at.toInt());
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withTargetScreenArea({ place.x, place.y, 1, 1 }),
        [safe = juce::Component::SafePointer<Waveform>(this)](int result)
    {
        if (safe == nullptr || result == 0) return;
        auto& w = *safe;
        const auto flip = [&w](std::atomic<bool>& setting) { setting.store(!setting.load()); w.processor.notifyStateChanged(); };
        if (result == all) w.setView({}, true);
        else if (result == trimmed) w.show(w.look.start, w.look.end);
        else if (result == loop) w.show(w.look.loopStart, w.look.loopEnd);
        else if (result == always) flip(w.processor.waveformAutoZoom);
        else if (result == zero) flip(w.processor.waveformSnapZero);
        if (w.onChange) w.onChange();
    });
}
}
