#include "SoundPanel.h"
#include "SoundMenu.h"
#include "Names.h"
#include "Settings.h"

namespace ui
{
namespace
{
    constexpr int margin = 16, gap = 16;
    constexpr juce::uint32 pointingDelay = 250, stayAfterPointing = 200, stayAfterChange = 900; // ms
    constexpr float nameSize = 16.0f;
    const char* const foldedKey = "newPanelFolded";
    const char* const filterTypes[] { "Low-pass", "High-pass", "Band-pass", "Notch" };
    const char* const partNames[] { "Sample", "Envelope", "Filter" };

    juce::uint32 clock() { return juce::Time::getMillisecondCounter(); }
}

template <typename F> void SoundPanel::forEachValue(F&& f)
{
    for (auto* v : { &lowKey, &highKey, &root, &lowVelocity, &highVelocity, &level, &pan, &pitch, &velocity,
                     &start, &end, &loopStart, &loopEnd, &crossfade, &softSkip, &velocityCurve, &attack, &decay, &sustain, &release, &cutoff, &resonance,
                     &filterAmount, &filterVelocity, &filterAttack, &filterDecay, &filterSustain, &filterRelease,
                     &output, &choke, &robin, &voices, &bend }) f(*v);
}
template <typename F> void SoundPanel::forEachValue(F&& f) const { const_cast<SoundPanel*>(this)->forEachValue([&](const SoundValue& v) { f(v); }); }

SoundPanel::SoundPanel(Processor& p, Sounds& s) : processor(p), sounds(s),
    lowKey(s, Value::lowKey, SoundValue::Style::text, "Keys"), highKey(s, Value::highKey, SoundValue::Style::text, juce::String::charToString(0x2013)),
    root(s, Value::root, SoundValue::Style::text, "Root"),
    lowVelocity(s, Value::lowVelocity, SoundValue::Style::text, "Velocity"), highVelocity(s, Value::highVelocity, SoundValue::Style::text, juce::String::charToString(0x2013)),
    velocityCurve(s, Value::velocityCurve, SoundValue::Style::text, "Curve"),
    level(s, Value::level, SoundValue::Style::knob, "Level"), pan(s, Value::pan, SoundValue::Style::knob, "Pan"),
    pitch(s, Value::pitch, SoundValue::Style::knob, "Pitch"), velocity(s, Value::velocity, SoundValue::Style::knob, "Velocity"),
    waveform(p, s),
    start(s, Value::start, SoundValue::Style::text, "Start"), end(s, Value::end, SoundValue::Style::text, "End"),
    loopStart(s, Value::loopStart, SoundValue::Style::text, "Loop"), loopEnd(s, Value::loopEnd, SoundValue::Style::text, juce::String::charToString(0x2013)),
    crossfade(s, Value::crossfade, SoundValue::Style::text, "Crossfade"), softSkip(s, Value::softSkip, SoundValue::Style::text, "Soft notes skip"),
    envelope(s, EnvelopeGraph::Kind::level), cutoffEnvelope(s, EnvelopeGraph::Kind::cutoff),
    attack(s, Value::attack, SoundValue::Style::text, "Attack"), decay(s, Value::decay, SoundValue::Style::text, "Decay"),
    sustain(s, Value::sustain, SoundValue::Style::text, "Sustain"), release(s, Value::release, SoundValue::Style::text, "Release"),
    filterAmount(s, Value::filterAmount, SoundValue::Style::text, "Amount"), filterVelocity(s, Value::filterVelocity, SoundValue::Style::text, "Velocity"),
    filterAttack(s, Value::filterAttack, SoundValue::Style::text, "Attack"), filterDecay(s, Value::filterDecay, SoundValue::Style::text, "Decay"),
    filterSustain(s, Value::filterSustain, SoundValue::Style::text, "Sustain"), filterRelease(s, Value::filterRelease, SoundValue::Style::text, "Release"),
    filter(p, s),
    cutoff(s, Value::cutoff, SoundValue::Style::text, "Cutoff"), resonance(s, Value::resonance, SoundValue::Style::text, "Resonance"),
    cutoffController(p, s, Value::cutoff), resonanceController(p, s, Value::resonance),
    output(s, Value::output, SoundValue::Style::text, "Output"), choke(s, Value::choke, SoundValue::Style::text, "Choke"),
    robin(s, Value::robin, SoundValue::Style::text, "Robin"), voices(s, Value::voices, SoundValue::Style::text, "Voices"),
    bend(s, Value::bend, SoundValue::Style::text, "Bend")
{
    setName("Sound panel");
    folded = juce::PropertiesFile(settingsOptions()).getBoolValue(foldedKey, false);

    const juce::String how = ". Shift is fine, Ctrl-click resets, double-click types";
    level.setTooltip("Level" + how);
    pan.setTooltip("Position in the stereo field" + how);
    pitch.setTooltip("Drag for semitones, with Shift for cents. Ctrl-click resets, double-click types");
    velocity.setTooltip("How much velocity changes the level. Below zero, harder playing is quieter");
    lowKey.setTooltip("Lowest key. Double-click to type a note or a number");
    highKey.setTooltip("Highest key. Double-click to type a note or a number");
    root.setTooltip("The key that plays the original pitch. Double-click to type a note or a number");
    lowVelocity.setTooltip("Lowest velocity that plays this sound");
    highVelocity.setTooltip("Highest velocity that plays this sound");
    start.setTooltip("Start of the used part of the file" + how);
    end.setTooltip("End of the used part of the file" + how);
    loopStart.setTooltip("Start of the loop" + how);
    loopEnd.setTooltip("End of the loop" + how);
    crossfade.setTooltip("Smooths the jump of the loop, over at most half of its length" + how);
    softSkip.setTooltip("How much of the beginning the softest notes leave out, for a softer attack. The hardest notes play all of it" + how);
    velocityCurve.setTooltip("How velocity changes the level, the cutoff envelope and what soft notes skip");
    reverse.setTooltip("Plays the sound backwards");
    keepLength.setTooltip("Transposed notes keep the length of the sample. Off, they get shorter or longer, as in Classic, and need far less CPU");
    snap.setTooltip("Markers dragged on the waveform stop only where all channels cross zero, which avoids clicks");
    attack.setTooltip("Time to reach full level" + how);
    decay.setTooltip("Time to fall to the sustain level" + how);
    sustain.setTooltip("Level while the key stays down" + how);
    release.setTooltip("Time to fade after the key" + how);
    filterAmount.setTooltip("How far the envelope moves the cutoff, in octaves. Below zero it closes. Works while the filter is on" + how);
    filterVelocity.setTooltip("How much softer notes move the cutoff less. At 0 % all notes move it the same" + how);
    filterAttack.setTooltip("Time to reach the full amount" + how);
    filterDecay.setTooltip("Time to fall to the sustain level" + how);
    filterSustain.setTooltip("Part of the amount that stays while the key is down" + how);
    filterRelease.setTooltip("Time to return to the cutoff after the key" + how);
    cutoff.setTooltip("Shift is fine, Ctrl-click resets, double-click types, right-click for MIDI");
    resonance.setTooltip("Peak at the cutoff. Shift is fine, Ctrl-click resets, double-click types, right-click for MIDI");
    filterPower.setTooltip("Filter on or off");
    filterType.setTooltip("Type of the filter");
    filterScope.setTooltip("A separate filter for each sound, or one for all");
    output.setTooltip("Stereo output of the plug-in");
    choke.setTooltip("Sounds in the same choke group cut each other off");
    robin.setTooltip("Sounds in the same round robin group take turns");
    voices.setTooltip("How many notes of this sound can play at once" + how);
    bend.setTooltip("Range of the pitch wheel, in semitones" + how);
    held.setTooltip("Plays while the key is held, then fades by the release time");
    oneShot.setTooltip("Plays to the end, also after the key is released");
    loop.setTooltip("Repeats the loop, also during the release");
    loopTail.setTooltip("Repeats the loop while the key is held, then plays on to the end");
    play.setTooltip("Hold to listen to this sound (Enter)");
    mute.setTooltip("Mute. Shift-click clears all mutes");
    solo.setTooltip("Solo. Shift-click clears all solos");
    mute.setTitle("Mute"); solo.setTitle("Solo");
    mute.setOnColours(colours::red, juce::Colour(0xff2a0b08));
    solo.setOnColours(colours::amber, juce::Colour(0xff2b1e02));

    forEachValue([this](SoundValue& v)
    {
        v.onChange = [this] { changed(); };
        addChildComponent(v);
    });
    for (auto* v : { &output, &choke, &robin, &velocityCurve }) { v->onMenu = [this, v] { showGroupMenu(*v, v->getLocalBounds(), sounds, v->value, [this] { if (onChange) onChange(); }); }; v->setMouseCursor(juce::MouseCursor::PointingHandCursor); }

    for (auto* b : { &play, &mute, &solo, &fold }) addChildComponent(b);
    for (auto* b : { &mute, &solo }) b->setCompact();
    play.onStateChange = [this] { listen(play.isDown() || listenKeyDown); };
    mute.onClick = [this] { if (juce::ModifierKeys::currentModifiers.isShiftDown()) sounds.clearMutes(); else sounds.toggleMute(sounds.focused()); changed(); };
    solo.onClick = [this] { if (juce::ModifierKeys::currentModifiers.isShiftDown()) sounds.clearSolos(); else sounds.toggleSolo(sounds.focused()); changed(); };
    waveform.onChange = [this] { changed(); };
    addChildComponent(waveform);
    levelTab.setButtonText("Level"); cutoffTab.setButtonText("Cutoff");
    levelTab.setTooltip("The envelope of the level"); cutoffTab.setTooltip("The envelope that moves the cutoff of the filter");
    levelTab.onClick = [this] { showEnvelope(false); }; cutoffTab.onClick = [this] { showEnvelope(true); };
    levelTab.setToggleState(true, juce::dontSendNotification);
    for (auto* b : { &levelTab, &cutoffTab }) { b->setCompact(); addChildComponent(b); }
    for (auto* g : std::initializer_list<Graph*> { &envelope, &cutoffEnvelope, &filter }) { g->onChange = [this] { changed(); }; addChildComponent(g); }
    filter.onRightClick = [this]
    {
        juce::PopupMenu menu;
        menu.setLookAndFeel(&getLookAndFeel());
        menu.addSectionHeader("MIDI controller");
        menu.addItem(1, "Cutoff...");
        menu.addItem(2, "Resonance...");
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&filter).withMousePosition(), [safe = juce::Component::SafePointer<SoundPanel>(this)](int result)
        {
            if (safe != nullptr && result != 0) (result == 1 ? safe->cutoffController : safe->resonanceController).showMenu();
        });
    };
    for (auto* c : { &cutoffController, &resonanceController })
    {
        c->setCompact();
        c->onChange = [this] { changed(); };
        c->onLearn = [this] { cutoffController.stopLearning(); resonanceController.stopLearning(); };
        addChildComponent(c);
    }
    cutoff.onRightClick = [this] { cutoffController.showMenu(); };
    resonance.onRightClick = [this] { resonanceController.showMenu(); };
    filterType.showArrow(); filterScope.showArrow();
    for (auto* b : { &filterPower, &filterType, &filterScope }) { b->setCompact(); addChildComponent(b); }
    filterPower.onClick = [this] { sounds.setFilterOn(!filterPower.getToggleState(), sounds.selected()); changed(); };
    filterType.onClick = [this] { showFilterTypes(); };
    filterScope.onClick = [this] { showFilterScope(); };
    for (size_t i = 0; i < tabs.size(); ++i)
    {
        tabs[i]->setCompact();
        tabs[i]->setToggleState(i == 0, juce::dontSendNotification);
        tabs[i]->onClick = [this, i] { show((Part)i); };
        addChildComponent(tabs[i]);
    }
    for (auto* b : { &reverse, &keepLength, &snap, &enlarge }) addChildComponent(b);
    reverse.onClick = [this] { sounds.setReversed(!sounds.allReversed(sounds.selected()), sounds.selected()); changed(); };
    keepLength.onClick = [this] { sounds.setKeepLength(!sounds.allKeepLength(sounds.selected()), sounds.selected()); changed(); };
    snap.onClick = [this] { processor.waveformSnapZero.store(!processor.waveformSnapZero.load()); processor.notifyStateChanged(); changed(); };
    enlarge.onClick = [this] { setEnlarged(!enlarged); };
    setEnlarged(false);
    fold.onClick = [this] { setFolded(!folded); };
    for (size_t i = 0; i < modes.size(); ++i)
    {
        modes[i]->setCompact();
        modes[i]->onClick = [this, i] { sounds.setPlayMode((PlayMode)i, sounds.selected()); changed(); };
        addChildComponent(modes[i]);
    }
    fold.setVisible(true);
    fold.setIcon(folded ? FlatButton::Icon::foldUp : FlatButton::Icon::foldDown);
}

int SoundPanel::idealHeight(int windowHeight)
{
    if (std::exchange(low, windowHeight < 600) != (windowHeight < 600)) resized();
    return folded ? headerHeight : headerHeight + bodyHeight() + footerHeight;
}

void SoundPanel::setEnlarged(bool e)
{
    enlarge.setIcon(e ? FlatButton::Icon::reduce : FlatButton::Icon::enlarge);
    enlarge.setTooltip(e ? "Back to the normal size (Esc)" : "Enlarge the waveform for precise trimming (Esc to return)");
    enlarge.setTitle(e ? "Reduce the waveform" : "Enlarge the waveform");
    if (std::exchange(enlarged, e) == e) return;
    resized();
    if (onFold) onFold();
}

void SoundPanel::setBelowMixer(bool b)
{
    if (std::exchange(belowMixer, b) != b && empty) repaint();
}

void SoundPanel::setFolded(bool f)
{
    folded = f;
    fold.setIcon(f ? FlatButton::Icon::foldUp : FlatButton::Icon::foldDown);
    fold.setTooltip(f ? "Unfold the panel" : "Fold the panel to give more room to the view above");
    juce::PropertiesFile prefs(settingsOptions());
    prefs.setValue(foldedKey, f);
    prefs.saveIfNeeded();
    resized();
    if (onFold) onFold();
}

void SoundPanel::listen(bool down)
{
    if (down && listening < 0 && processor.requestAudition(sounds.focused())) listening = sounds.focused();
    else if (!down && std::exchange(listening, -1) >= 0) processor.releaseAudition();
}

bool SoundPanel::listenWithKey()
{
    if (sounds.focused() < 0) return false;
    listenKeyDown = true;
    listen(true);
    return true;
}

void SoundPanel::checkListenKey()
{
    if (!listenKeyDown || juce::KeyPress::isKeyCurrentlyDown(juce::KeyPress::returnKey)) return;
    listenKeyDown = false;
    listen(play.isDown());
}

bool SoundPanel::isTyping() const { bool typing = false; forEachValue([&](const SoundValue& v) { typing = typing || v.isTyping(); }); return typing; }

bool SoundPanel::cancelGesture()
{
    bool done = waveform.cancel();
    for (auto* g : std::initializer_list<Graph*> { &envelope, &cutoffEnvelope, &filter }) done = g->cancel() || done;
    for (auto* c : { &cutoffController, &resonanceController }) done = c->stopLearning() || done;
    forEachValue([&](SoundValue& v) { done = v.cancel() || done; });
    if (!done && enlarged) { setEnlarged(false); return true; }
    return done;
}

std::optional<Value> SoundPanel::valueInUse(bool pointingCounts)
{
    const auto time = clock();
    const SoundValue* used = nullptr;
    const SoundValue* under = nullptr;
    forEachValue([&](const SoundValue& v)
    {
        const bool onMap = v.value >= Value::lowKey; // zones are changed where they can be seen
        if (onMap || !v.isShowing()) return;
        if (v.isHeld() || v.isTyping()) used = &v;
        if (v.isMouseOver(true)) under = &v;
    });
    if (std::exchange(pointedAt, under) != under) pointedSince = time;
    if (sounds.selected().count() < 2) { shownValue.reset(); return {}; }
    const bool one = sounds.sharedFilter(); // then there is nothing to compare
    if (used != nullptr && one && isFilter(used->value)) { shownValue.reset(); return {}; }
    if (under != nullptr && one && isFilter(under->value)) under = nullptr;
    auto usedValue = used != nullptr ? std::optional(used->value) : envelope.valueInUse();
    if (!usedValue) usedValue = cutoffEnvelope.valueInUse();
    if (!usedValue && !one) usedValue = filter.valueInUse();
    if (usedValue) { shownValue = *usedValue; shownUntil = time + stayAfterChange; }
    else if (pointingCounts && under != nullptr && (shownValue || time - pointedSince >= pointingDelay))
    {
        if (shownValue != under->value || shownUntil < time + stayAfterPointing) shownUntil = time + stayAfterPointing;
        shownValue = under->value;
    }
    else if (shownValue && (int)(time - shownUntil) >= 0) shownValue.reset();
    return shownValue;
}

void SoundPanel::showFilterTypes()
{
    const auto targets = sounds.selected();
    const int now = sounds.filterType(sounds.focused());
    bool same = true;
    for (int i = 0; i < Processor::numSlots; ++i) same = same && (!targets[(size_t)i] || sounds.filterType(i) == now);
    juce::PopupMenu menu;
    menu.setLookAndFeel(&getLookAndFeel());
    for (int i = 0; i < 4; ++i) menu.addItem(1 + i, filterTypes[i], true, same && i == now);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&filterType), [safe = juce::Component::SafePointer<SoundPanel>(this), targets](int result)
    {
        if (safe == nullptr || result == 0) return;
        safe->sounds.setFilterType(result - 1, targets);
        safe->changed();
    });
}

void SoundPanel::showFilterScope()
{
    const bool shared = sounds.sharedFilter();
    juce::PopupMenu menu;
    menu.setLookAndFeel(&getLookAndFeel());
    menu.addItem(1, "Separate filter for each sound", true, !shared);
    menu.addItem(2, "One filter for all sounds", true, shared);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&filterScope), [safe = juce::Component::SafePointer<SoundPanel>(this)](int result)
    {
        if (safe == nullptr || result == 0) return;
        safe->sounds.shareFilter(result == 2);
        safe->changed();
    });
}

//==============================================================================
void SoundPanel::update()
{
    const auto& selected = sounds.selected();
    const int focus = sounds.focused();
    const bool nowEmpty = focus < 0;
    juce::String nowName, nowNumber;
    bool nowMissing = false, nowLooping = false;
    const bool nowShifting = processor.getActivePitchMode() != Processor::classicPitchMode;
    juce::String nowWaveName;
    if (!nowEmpty)
    {
        const auto sample = std::atomic_load(&processor.getSlot(focus).sample);
        const bool one = selected.count() == 1;
        nowMissing = one && processor.isSampleMissing(focus);
        nowName = one && sample ? juce::File(sample->path).getFileNameWithoutExtension() + (nowMissing ? " (file missing)" : "")
                                : juce::String((int)selected.count()) + " sounds";
        nowNumber = one ? "Slot " + juce::String(focus + 1) : juce::String();
        if (!one && sample) nowWaveName = juce::File(sample->path).getFileNameWithoutExtension(); // the waveform shows one of them
        play.setEnabled(!processor.isSampleMissing(focus));
        bool allMuted = true, allSoloed = true, sameMode = true;
        const auto mode = sounds.playMode(focus);
        nowLooping = mode == PlayMode::loop || mode == PlayMode::loopThenTail;
        reverse.setToggleState(sounds.allReversed(selected), juce::dontSendNotification);
        keepLength.setToggleState(sounds.allKeepLength(selected), juce::dontSendNotification);
        bool allFiltered = true, sameType = true;
        for (int i = 0; i < Processor::numSlots; ++i)
        {
            if (!selected[(size_t)i]) continue;
            allFiltered = allFiltered && sounds.filterOn(i);
            sameType = sameType && sounds.filterType(i) == sounds.filterType(focus);
        }
        filterPower.setToggleState(allFiltered, juce::dontSendNotification);
        for (juce::Component* c : std::initializer_list<juce::Component*> { &cutoff, &resonance, &filterAmount, &filterVelocity, &filterAttack, &filterDecay, &filterSustain, &filterRelease }) c->setAlpha(allFiltered ? 1.0f : 0.65f);
        filterType.setButtonText(sameType ? filterTypes[sounds.filterType(focus)] : "Mixed");
        filterScope.setButtonText(sounds.sharedFilter() ? "All sounds" : one ? "This sound" : "Each sound");
        filterScope.setToggleState(sounds.sharedFilter(), juce::dontSendNotification);
        cutoffController.update(); resonanceController.update();
        snap.setToggleState(processor.waveformSnapZero.load(), juce::dontSendNotification);
        for (int i = 0; i < Processor::numSlots; ++i)
        {
            if (!selected[(size_t)i]) continue;
            allMuted = allMuted && processor.getSlot(i).muted.load();
            allSoloed = allSoloed && processor.getSlot(i).soloed.load();
            sameMode = sameMode && sounds.playMode(i) == mode;
        }
        mute.setToggleState(allMuted, juce::dontSendNotification);
        solo.setToggleState(allSoloed, juce::dontSendNotification);
        for (size_t i = 0; i < modes.size(); ++i) modes[i]->setToggleState(sameMode && (size_t)mode == i, juce::dontSendNotification);
    }
    if (listening >= 0 && listening != focus) listen(false);
    if (nowEmpty && enlarged) setEnlarged(false);
    if (waveform.isVisible()) waveform.update();
    envelope.update(); cutoffEnvelope.update(); filter.update();

    unsigned int width = 0;
    forEachValue([&](SoundValue& v) { v.update(); width = width * 31u + (unsigned int)v.idealWidth(); });
    for (auto* b : std::initializer_list<FlatButton*> { &cutoffController, &resonanceController, &filterType, &filterScope }) width = width * 31u + (unsigned int)b->getButtonText().hashCode();
    const bool changed = nowName != name || nowNumber != number || nowEmpty != empty || nowMissing != missing || nowLooping != looping || nowShifting != shifting || nowWaveName != waveName;
    if (!changed && width == contentWidth) return;
    name = nowName; number = nowNumber; empty = nowEmpty; missing = nowMissing; looping = nowLooping; shifting = nowShifting; waveName = nowWaveName; contentWidth = width;
    resized();
    if (waveform.isVisible()) waveform.update();
    if (changed) repaint();
}

bool SoundPanel::isShown(Part p) const { return layout == Layout::allParts || p == (layout == Layout::tabs ? part : Part::sample); }

void SoundPanel::show(Part p)
{
    part = p;
    for (size_t i = 0; i < tabs.size(); ++i) tabs[i]->setToggleState((size_t)p == i, juce::dontSendNotification);
    resized();
    update();
    repaint();
}

void SoundPanel::showEnvelope(bool ofCutoff)
{
    showsCutoff = ofCutoff;
    levelTab.setToggleState(!ofCutoff, juce::dontSendNotification);
    cutoffTab.setToggleState(ofCutoff, juce::dontSendNotification);
    resized();
    update();
    repaint();
}

// Takes the title or the tabs off the header and returns the rest of it.
juce::Rectangle<int> SoundPanel::header(Part p, juce::Rectangle<int>& area)
{
    auto row = area.removeFromTop(low ? 26 : 28);
    if (layout == Layout::tabs)
    {
        int width = 4;
        for (auto* b : tabs) width += b->idealWidth();
        tabsArea = row.removeFromLeft(width).withSizeKeepingCentre(width, 24);
        auto inner = tabsArea.reduced(2);
        for (auto* b : tabs) b->setBounds(inner.removeFromLeft(b->idealWidth()));
        row.removeFromLeft(10);
        return row;
    }
    if (p == Part::filter) return row; // its button comes first
    auto& title = titles[(size_t)p];
    title = row.removeFromLeft((int)std::ceil(textWidth(partNames[(size_t)p], 13.0f, true)) + 8);
    return row;
}

// One line of numbers if they fit, or the given lines.
void SoundPanel::placeValues(juce::Rectangle<int>& area, const Rows& rows)
{
    const auto widthOf = [](juce::Component* c)
    {
        if (auto* v = dynamic_cast<SoundValue*>(c)) return v->idealWidth();
        return dynamic_cast<FlatButton*>(c)->idealWidth();
    };
    const auto after = [this](juce::Component* c) { return c == &loopStart || c == &filterAmount ? 3 : c == &cutoff || c == &resonance ? 2 : 10; };
    int total = 0;
    for (const auto& row : rows) for (auto* c : row) if (c->isVisible()) total += widthOf(c) + after(c);
    const bool oneLine = total - 10 <= area.getWidth() + 2;
    const int lineHeight = low ? 20 : 22, lines = oneLine ? 1 : (int)rows.size();
    auto footer = area.removeFromBottom(lines * lineHeight + 2).withTrimmedTop(2);
    footer.setLeft(footer.getX() - 2);
    auto line = footer.removeFromTop(lineHeight);
    for (size_t i = 0; i < rows.size(); ++i)
    {
        if (i > 0 && !oneLine) line = footer.removeFromTop(lineHeight);
        for (auto* c : rows[i])
        {
            if (!c->isVisible()) continue;
            const int width = juce::jmin(line.getWidth(), widthOf(c));
            c->setBounds(line.removeFromLeft(width).withSizeKeepingCentre(width, 20));
            line.removeFromLeft(after(c));
        }
    }
}

void SoundPanel::placeSample(juce::Rectangle<int> area)
{
    auto top = header(Part::sample, area);
    const auto place = [&top](FlatButton& b, int width) { b.setBounds(top.removeFromRight(width).withSizeKeepingCentre(width, 24)); top.removeFromRight(4); };
    place(enlarge, 28);
    snap.setButtonText("Snap to zero");
    if (shifting && snap.idealWidth() + reverse.idealWidth() + keepLength.idealWidth() + 12 > top.getWidth()) snap.setButtonText("Snap");
    place(snap, snap.idealWidth());
    if (shifting) place(keepLength, keepLength.idealWidth());
    place(reverse, reverse.idealWidth());
    waveNameArea = top.withTrimmedRight(8);
    softSkip.setLabel("Soft notes skip");
    if (start.idealWidth() + end.idealWidth() + softSkip.idealWidth() + 20 > area.getWidth()) softSkip.setLabel("Skip");
    if (looping) placeValues(area, { { &start, &end, &softSkip }, { &loopStart, &loopEnd, &crossfade } });
    else placeValues(area, { { &start, &end, &softSkip } });
    waveform.setBounds(area);
}

void SoundPanel::placeEnvelope(juce::Rectangle<int> area)
{
    auto top = header(Part::envelope, area);
    envelopesArea = top.removeFromRight(levelTab.idealWidth() + cutoffTab.idealWidth() + 4).withSizeKeepingCentre(levelTab.idealWidth() + cutoffTab.idealWidth() + 4, 24);
    auto inner = envelopesArea.reduced(2);
    levelTab.setBounds(inner.removeFromLeft(levelTab.idealWidth())); cutoffTab.setBounds(inner);
    if (showsCutoff) placeValues(area, { { &filterAmount, &filterVelocity }, { &filterAttack, &filterDecay }, { &filterSustain, &filterRelease } });
    else placeValues(area, { { &attack, &decay }, { &sustain, &release } });
    (showsCutoff ? cutoffEnvelope : envelope).setBounds(area);
}

void SoundPanel::placeFilter(juce::Rectangle<int> area)
{
    auto top = header(Part::filter, area);
    filterPower.setBounds(top.removeFromLeft(26).withSizeKeepingCentre(26, 24));
    const auto place = [&top](FlatButton& b) { b.setBounds(top.removeFromRight(b.idealWidth()).withSizeKeepingCentre(b.idealWidth(), 24)); top.removeFromRight(2); };
    place(filterScope); place(filterType);
    // Without room for the title, the type says enough.
    if (layout != Layout::tabs && top.getWidth() >= (int)textWidth(partNames[2], 13.0f, true) + 4) titles[2] = top.withTrimmedLeft(4);
    placeValues(area, { { &cutoff, &cutoffController }, { &resonance, &resonanceController } });
    filter.setBounds(area);
}

void SoundPanel::resized()
{
    auto area = getLocalBounds().withTrimmedTop(1).reduced(margin, 0);
    const bool wide = area.getWidth() >= 620, open = !folded || enlarged;
    // Enlarged, the waveform keeps most of the height; the other parts need a row of their own below it.
    layout = enlarged ? (area.getWidth() >= 860 && getHeight() >= 480 ? Layout::allParts : Layout::sampleOnly)
                      : area.getWidth() >= 968 ? Layout::allParts : Layout::tabs;
    titles = {}; tabsArea = envelopesArea = waveNameArea = {};
    const auto show = [](juce::Component& c, bool visible) { c.setVisible(visible); };
    const auto place = [](juce::Rectangle<int>& row, juce::Component& c, int width, int height, bool fromRight = false)
    {
        c.setBounds((fromRight ? row.removeFromRight(width) : row.removeFromLeft(width)).withSizeKeepingCentre(width, height));
    };

    for (juce::Component* c : std::initializer_list<juce::Component*> { &play, &mute, &solo, &lowKey, &highKey, &root }) show(*c, !empty);
    for (auto* v : { &lowVelocity, &highVelocity }) show(*v, !empty && wide);
    const bool withCurve = area.getWidth() >= 760;
    show(velocityCurve, !empty && withCurve);
    for (juce::Component* c : std::initializer_list<juce::Component*> { &output, &choke, &robin, &voices, &bend }) show(*c, !empty && open);
    for (auto* v : { &level, &pan, &pitch, &velocity }) show(*v, !empty && open);
    const bool filled = !empty && open, sample = filled && isShown(Part::sample), shape = filled && isShown(Part::envelope), tone = filled && isShown(Part::filter);
    for (juce::Component* c : std::initializer_list<juce::Component*> { &waveform, &reverse, &snap, &enlarge, &start, &end, &softSkip }) show(*c, sample);
    show(keepLength, sample && shifting); // Classic never keeps it
    for (auto* v : { &loopStart, &loopEnd, &crossfade }) show(*v, sample && looping);
    for (juce::Component* c : std::initializer_list<juce::Component*> { &envelope, &attack, &decay, &sustain, &release }) show(*c, shape && !showsCutoff);
    for (juce::Component* c : std::initializer_list<juce::Component*> { &cutoffEnvelope, &filterAmount, &filterVelocity, &filterAttack, &filterDecay, &filterSustain, &filterRelease }) show(*c, shape && showsCutoff);
    for (auto* b : { &levelTab, &cutoffTab }) show(*b, shape);
    for (juce::Component* c : std::initializer_list<juce::Component*> { &filter, &cutoff, &resonance, &cutoffController, &resonanceController, &filterPower, &filterType, &filterScope }) show(*c, tone);
    for (auto* b : tabs) show(*b, filled && layout == Layout::tabs);
    for (auto* b : modes) show(*b, !empty && open);
    show(fold, !enlarged);

    auto top = area.removeFromTop(headerHeight - 1);
    place(top, fold, 28, 28, true);
    if (empty) { repaint(); return; }

    top.removeFromRight(8);
    const auto pair = [&](SoundValue& low, SoundValue& high) { place(top, high, high.idealWidth(), 26, true); top.removeFromRight(3); place(top, low, low.idealWidth(), 26, true); top.removeFromRight(12); };
    if (withCurve) { place(top, velocityCurve, velocityCurve.idealWidth(), 26, true); top.removeFromRight(12); }
    if (wide) pair(lowVelocity, highVelocity);
    place(top, root, root.idealWidth(), 26, true);
    top.removeFromRight(12);
    pair(lowKey, highKey);

    place(top, play, 30, 30);
    top.removeFromLeft(8);
    const int numberWidth = number.isEmpty() ? 0 : (int)std::ceil(textWidth(number, 13.0f)) + 10;
    const int room = top.getWidth() - numberWidth - 52;
    const auto oldName = nameArea.getUnion(numberArea);
    nameArea = top.removeFromLeft(juce::jlimit(0, juce::jmax(0, room), (int)std::ceil(textWidth(name, nameSize, true)) + 2));
    top.removeFromLeft(8);
    numberArea = top.removeFromLeft(numberWidth);
    if (oldName != nameArea.getUnion(numberArea)) repaint(oldName.getUnion(nameArea).getUnion(numberArea));
    place(top, mute, 22, 20);
    top.removeFromLeft(2);
    place(top, solo, 22, 20);
    if (!open) return;

    auto body = area.removeFromTop(enlarged ? juce::jmax(bodyHeight(), area.getHeight() - footerHeight) : bodyHeight());
    if (enlarged)
    {
        const bool all = layout == Layout::allParts;
        auto row = body.removeFromBottom(all ? 156 : low ? 72 : 92).withTrimmedTop(all ? 8 : 4);
        auto knobs = row.removeFromLeft(4 * 84).withSizeKeepingCentre(4 * 84, juce::jmin(row.getHeight() - 4, 84));
        for (auto* v : { &level, &pan, &pitch, &velocity }) v->setBounds(knobs.removeFromLeft(84));
        placeSample(body);
        if (all)
        {
            row.removeFromLeft(gap);
            placeFilter(row.removeFromRight((row.getWidth() - gap) / 2));
            placeEnvelope(row.withTrimmedRight(gap));
        }
    }
    else
    {
        const bool roomy = body.getWidth() >= 800;
        auto knobs = body.removeFromLeft(roomy ? 168 : 150);
        body.removeFromLeft(roomy ? gap : 16);
        const int height = low ? 68 : 84;
        auto upper = knobs.removeFromTop(height), lower = knobs.removeFromBottom(height + 2).withTrimmedBottom(2);
        const int width = (knobs.getWidth() - 10) / 2;
        level.setBounds(upper.removeFromLeft(width)); pan.setBounds(upper.removeFromRight(width));
        pitch.setBounds(lower.removeFromLeft(width)); velocity.setBounds(lower.removeFromRight(width));
        if (layout == Layout::tabs)
        {
            if (part == Part::sample) placeSample(body); else if (part == Part::envelope) placeEnvelope(body); else placeFilter(body);
        }
        else
        {
            const int width3 = body.getWidth() - 2 * gap;
            placeFilter(body.removeFromRight(juce::jlimit(230, 340, width3 * 27 / 100)));
            body.removeFromRight(gap);
            placeEnvelope(body.removeFromRight(juce::jlimit(208, 320, width3 * 25 / 100)));
            placeSample(body.withTrimmedRight(gap));
        }
    }

    // Full words where there is room for them.
    auto bottom = area.removeFromTop(footerHeight);
    loopTail.setButtonText("Loop, then tail"); output.setLabel("Output"); robin.setLabel("Robin");
    const auto needed = [&]
    {
        int w = 4;
        for (auto* b : modes) w += b->idealWidth();
        for (auto* v : { &output, &choke, &robin, &voices, &bend }) w += v->idealWidth();
        return w;
    };
    if (needed() + 5 * 6 > bottom.getWidth()) { loopTail.setButtonText("Loop + tail"); output.setLabel("Out"); robin.setLabel("RR"); }
    const int space = juce::jlimit(2, 20, (bottom.getWidth() - needed()) / 5);
    int modesWidth = 4;
    for (auto* b : modes) modesWidth += b->idealWidth();
    modesArea = bottom.removeFromLeft(modesWidth).withSizeKeepingCentre(modesWidth, 28);
    auto inner = modesArea.reduced(2);
    for (auto* b : modes) b->setBounds(inner.removeFromLeft(b->idealWidth()));
    for (auto* v : { &output, &choke, &robin, &voices, &bend }) { bottom.removeFromLeft(space); place(bottom, *v, v->idealWidth(), 26); }
}

void SoundPanel::paint(juce::Graphics& g)
{
    g.fillAll(colours::base);
    g.setColour(juce::Colours::black);
    g.fillRect(0, 0, getWidth(), 1);
    if (empty)
    {
        g.setColour(colours::textDim); g.setFont(font(13.0f));
        g.drawText(belowMixer ? "Click a row, or play a key, to edit its sound" : "Click a zone, or play a key, to edit its sound", getLocalBounds().reduced(48, 0), juce::Justification::centred, true);
        return;
    }
    g.setColour(missing ? colours::red : colours::text); g.setFont(font(nameSize, true));
    g.drawText(shortened(name, (float)nameArea.getWidth(), nameSize, true), nameArea, juce::Justification::centredLeft, false);
    g.setColour(colours::textDim); g.setFont(font(13.0f));
    g.drawText(number, numberArea, juce::Justification::centredLeft, false);
    if (folded && !enlarged) return;
    g.setFont(font(13.0f));
    g.drawText(shortened(waveName, (float)waveNameArea.getWidth(), 13.0f), waveNameArea, juce::Justification::centredLeft, false);
    g.setColour(colours::text); g.setFont(font(13.0f, true));
    for (size_t i = 0; i < titles.size(); ++i) g.drawText(partNames[i], titles[i], juce::Justification::centredLeft, false);
    g.setColour(colours::well);
    for (const auto& tabbed : { tabsArea, envelopesArea }) if (!tabbed.isEmpty()) g.fillRoundedRectangle(tabbed.toFloat(), 6.0f);
    g.setColour(colours::line);
    g.fillRect(margin, modesArea.getY() - 5, getWidth() - 2 * margin, 1);
    g.setColour(colours::well);
    g.fillRoundedRectangle(modesArea.toFloat(), 6.0f);
}
}
