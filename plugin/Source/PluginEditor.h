// The Ghost Bush panel in the "gold sections" look. Laid out at 1040 x 664 units with the numbers of the approved draft
// (25 December 2026) and scaled to the window by the Zoom menu (75% to 200%, saved with the project).
//
// Drawing is split in two so the panel stays light to draw (as in TZULATOR and KIOKUITO):
//   - the fixed artwork (frames, titles, labels) is a child component drawn once into a stored picture (again only when the
//     window opens or the zoom changes);
//   - 30 times a second only the live parts are redrawn, and only if what they show has changed: the four pictures of the
//     recordings, the words, the values, the flow lines. Nothing is drawn while the window is closed.

#pragma once

#include "PluginProcessor.h"
#include "Controls.h"

#include <array>

// What a sampler holds: its sound, and where it plays or records.
class GbWave : public juce::Component
{
public:
    GbWave (GhostBushAudioProcessor&, int sampler);
    void paint (juce::Graphics&) override;
    void tick();                                             // takes over what the sampler is doing; redraws if it changed
    static constexpr float kW = 208.0f, kH = 62.0f;
    bool showsSound() const { return any; }                  // for the check program
private:
    GhostBushAudioProcessor& proc;
    const int sampler;
    std::array<float, ghostbush::kBars> bars {};
    int state = -1;
    float place = 0.0f;
    bool any = false;
};

class GhostBushPanel : public juce::Component, private juce::Timer
{
public:
    explicit GhostBushPanel (GhostBushAudioProcessor&);
    ~GhostBushPanel() override;

    void paintOverChildren (juce::Graphics&) override;
    void attachPopups (juce::Component* parent);
    void tickNow() { timerCallback(); }                      // for the check program: what the timer does 30 times a second

    std::function<void (int)> onZoomChosen;
    juce::ComboBox& getZoomMenu() { return zoomMenu; }
    juce::ComboBox& getPresetMenu() { return presetMenu; }
    juce::PopupMenu rootMenu() const;
    void chooseRoot (int note);

    // For the check program
    juce::Component& getBackdrop() { return backdrop; }
    const juce::Array<juce::Rectangle<int>>& lastTickAreas() const { return tickAreas; }
    std::vector<juce::Rectangle<float>> textBoxes();
    juce::Component* findControl (const juce::String& id) const;
    juce::String shownText (const juce::String& id) const;

    // The words on the panel (also used by the check program)
    juce::String stateWords (int sampler) const;
    juce::String rightWords (int sampler) const;
    juce::String messageWords() const;
    juce::String flowState() const;                          // which lines are lit: the circle to 1, 2, 3, 4, then who bends 1, 2, 3, 4

private:
    struct Backdrop : public juce::Component { void paint (juce::Graphics& g) override { GhostBushPanel::paintArt (g); } };
    // One live part: where it is, how to draw it, and what it depends on (redrawn when that changes).
    struct Live
    {
        juce::String id;
        juce::Rectangle<float> area;
        std::function<juce::String()> state;
        std::function<void (juce::Graphics&, const juce::String&)> draw;
        juce::String shown;
    };

    static void paintArt (juce::Graphics&);
    static void paintFlow (juce::Graphics&, const juce::String& state);
    void timerCallback() override;
    void keep (const juce::String& name, std::unique_ptr<juce::Component>, juce::Rectangle<float>);
    void knob (const juce::String& id, float cx, float cy, float ring, bool middleDot, std::function<juce::String()> words, float width);
    void segs (const juce::String& id, juce::StringArray labels, juce::Rectangle<float>, GbSegments::Kind);
    void menu (const juce::String& id, juce::Rectangle<float>, const juce::StringArray& shorter = {});
    GbButton& button (const juce::String& id, float cx, float cy, bool latching, float size = 1.0f);
    void push (const juce::String& name, const juce::String& label, juce::Rectangle<float>, std::function<void()>);
    void buildSampler (int);
    void updateLamps();
    void updateMenus();
    juce::RangedAudioParameter& param (const juce::String& id) const;
    float raw (const juce::String& id) const;
    float heardPitch (int sampler) const;

    GhostBushAudioProcessor& proc;
    GbLookAndFeel lnf;
    Backdrop backdrop;
    std::vector<std::unique_ptr<juce::Component>> owned;
    std::vector<std::pair<juce::String, juce::Component*>> byId;
    std::vector<Live> lives;
    juce::Array<juce::Rectangle<int>> tickAreas;
    struct PresetMenu : public juce::ComboBox { void showPopup() override { setSelectedId (0, juce::dontSendNotification); juce::ComboBox::showPopup(); } };
    juce::ComboBox zoomMenu;
    PresetMenu presetMenu;
    std::array<GbWave*, ghostbush::kSamplers> waves {};
    int ticks = 0;
};

class GhostBushAudioProcessorEditor : public juce::AudioProcessorEditor
{
public:
    explicit GhostBushAudioProcessorEditor (GhostBushAudioProcessor&);
    void paint (juce::Graphics&) override;
    void resized() override;
    GhostBushPanel& getPanel() { return panel; }

private:
    void applyZoom (int zoomIndex);
    GhostBushAudioProcessor& proc;
    GhostBushPanel panel;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GhostBushAudioProcessorEditor)
};
