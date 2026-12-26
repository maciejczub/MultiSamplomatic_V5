#include "SoundMenu.h"

namespace ui
{
namespace
{
    juce::PopupMenu::Item item(int id, const juce::String& text, const juce::String& key = {}, bool enabled = true)
    {
        juce::PopupMenu::Item i(text);
        i.itemID = id;
        i.isEnabled = enabled;
        i.shortcutKeyDescription = key;
        return i;
    }
    int idOf(Arrange how) { return 100 + (int)how; }
}

void showSoundMenu(juce::Component& target, Sounds& sounds)
{
    enum { duplicate = 1, all, remove, file };
    const auto targets = sounds.selected(); // a note played meanwhile can select another sound
    const int count = (int)targets.count();
    if (count == 0) return;

    juce::PopupMenu menu;
    menu.setLookAndFeel(&target.getLookAndFeel());
    if (count > 1)
    {
        menu.addSectionHeader("Arrange " + juce::String(count) + " sounds");
        menu.addItem(idOf(Arrange::oneKeyEach), "One key each");
        menu.addItem(idOf(Arrange::spread), "Spread evenly over their range");
        const bool fits = count <= 127; // one velocity each
        menu.addItem(idOf(Arrange::layersByName), "Velocity layers, by file name", fits);
        menu.addItem(idOf(Arrange::layersByLoudness), "Velocity layers, by loudness (RMS)", fits);
        menu.addItem(idOf(Arrange::layersByPeak), "Velocity layers, by peak", fits);
        menu.addItem(idOf(Arrange::reverseLayers), "Reverse layer order");
        menu.addSeparator();
    }
    menu.addItem(idOf(Arrange::fullVelocity), "Full velocity range");
    menu.addItem(idOf(Arrange::wholeKeyboard), "Stretch over the whole keyboard");
    menu.addSeparator();
    menu.addItem(item(duplicate, "Duplicate", "Alt-drag", sounds.canDuplicate(targets)));
    const int one = sounds.focused();
    if (sounds.onFileAction)
    {
        const bool missing = sounds.isMissing(one);
        const auto fileItem = [&](Sounds::FileAction action, const juce::String& text, bool enabled) { menu.addItem(file + (int)action, text, enabled && count == 1); };
        fileItem(Sounds::FileAction::replace, juce::String(missing ? "Locate file" : "Replace file") + juce::String::charToString(0x2026), true);
        fileItem(Sounds::FileAction::showPath, "Show file path", true);
        fileItem(Sounds::FileAction::openFolder, "Open its folder", !missing);
    }
    menu.addSeparator();
    menu.addItem(item(all, "Select all", "Ctrl+A"));
    menu.addItem(item(remove, count > 1 ? "Delete " + juce::String(count) + " sounds" : juce::String("Delete"), "Del"));

    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&target).withMousePosition(),
        [safe = juce::Component::SafePointer<juce::Component>(&target), &sounds, targets, one](int result)
    {
        if (safe == nullptr || result == 0) return;
        if (result == duplicate) sounds.duplicate(targets);
        else if (result == all) sounds.select(sounds.found());
        else if (result == remove) sounds.remove(targets);
        else if (result >= file && result < 100) sounds.onFileAction((Sounds::FileAction)(result - file), one);
        else sounds.arrange((Arrange)(result - idOf((Arrange)0)), targets);
    });
}

void showGroupMenu(juce::Component& target, juce::Rectangle<int> area, Sounds& sounds, Value kind, std::function<void()> onChange)
{
    constexpr int offId = 1, orderIds = 100;
    const auto targets = sounds.selected(); // a note played meanwhile can select another sound
    const int now = (int)sounds.get(sounds.focused(), kind);
    bool same = true;
    for (int i = 0; i < Processor::numSlots; ++i) same = same && (!targets[(size_t)i] || (int)sounds.get(i, kind) == now);

    juce::PopupMenu menu;
    menu.setLookAndFeel(&target.getLookAndFeel());
    if (kind == Value::velocityCurve)
    {
        menu.addSectionHeader("How velocity is felt");
        const char* const curves[] { "Linear", "Soft: a light touch is enough", "Hard: loud only when played hard" };
        for (int i = 0; i < 3; ++i) menu.addItem(offId + i, curves[i], true, same && now == i);
    }
    else menu.addSectionHeader(kind == Value::output ? "Stereo output" : kind == Value::choke ? "Choke group: cut each other off" : "Round robin group: take turns");
    if (kind == Value::choke || kind == Value::robin) menu.addItem(offId, "Off", true, same && now == 0);
    for (int i = 1; i <= (kind == Value::velocityCurve ? 0 : 16); ++i) menu.addItem(offId + i, juce::String(i), true, same && now == i);
    const int group = kind == Value::robin && same ? now : 0;
    if (group > 0)
    {
        menu.addSeparator();
        menu.addSectionHeader("Order in group " + juce::String(group));
        const char* const orders[] { "Sequential", "Random", "Random, no repeat", "Shuffle" };
        for (int i = 0; i < 4; ++i) menu.addItem(orderIds + i, orders[i], true, sounds.robinOrder(group) == i);
    }
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&target).withTargetScreenArea(target.localAreaToGlobal(area)),
        [safe = juce::Component::SafePointer<juce::Component>(&target), &sounds, kind, targets, group, onChange](int result)
    {
        if (safe == nullptr || result == 0) return;
        if (result >= orderIds) sounds.setRobinOrder(group, result - orderIds);
        else sounds.setAll(kind, result - offId, targets);
        if (onChange) onChange();
    });
}
}
