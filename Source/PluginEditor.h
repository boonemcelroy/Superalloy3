/*
  ==============================================================================
    Superalloy 3 — PluginEditor.h (v0.2)
    1000 x 640 logical, resizable 70-160 % at a fixed aspect ratio; the size is
    saved with the session.

      Faceplate  Rendered in Blender (Cycles): graphite anodised aluminium,
                 diamond-cut chamfers, silk-screened legends, recessed glass
                 displays, slotted fader beds (Resources/UI, render/panel_plate.py).
      Header     METAL, EQ (Superalloy 2 at Gate Below), BYPASS.
      Hero       The full chain rendered in Blender (render/hero_scene.py): T1
                 step-up, the gated metal (a toroidal winding between two 60 kV
                 gate electrodes), T2 step-down. The windings take the selected
                 metal's colour and glow live from the winding temperature: the
                 blackbody colour and brightness, added in linear light over the
                 render with its spill on the stage and the porcelain and its
                 bloom. Callouts: step-up and bus voltage, gate voltage, winding
                 temperature. The SIDECHAIN fold-out opens over it.
      Panel      DRIVE and OUTPUT on rendered fader caps; gain reduction (LED
                 bar, number, peak hold, the zone the programme is in); SIDECHAIN.
  ==============================================================================
*/
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"
#include <array>
#include <vector>

namespace s3ui
{
    enum class Weight { regular, medium, semibold };
    juce::Font font (float height, Weight weight = Weight::medium, float tracking = 0.0f);

    // Barlow Semi Condensed (SIL OFL 1.1), embedded; shared while any editor is open
    struct FontSet
    {
        FontSet();
        std::array<juce::Typeface::Ptr, 3> faces;
    };
}

class SuperalloyLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    SuperalloyLookAndFeel();
    void drawComboBox (juce::Graphics&, int width, int height, bool isButtonDown,
                       int buttonX, int buttonY, int buttonW, int buttonH, juce::ComboBox&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override;
    void positionComboBoxText (juce::ComboBox&, juce::Label&) override;
    juce::Font getPopupMenuFont() override;
    void drawPopupMenuBackground (juce::Graphics&, int width, int height) override;
    void drawLinearSlider (juce::Graphics&, int x, int y, int width, int height,
                           float sliderPos, float minSliderPos, float maxSliderPos,
                           juce::Slider::SliderStyle, juce::Slider&) override;
    int getSliderThumbRadius (juce::Slider&) override;
    juce::Font getLabelFont (juce::Label&) override;

private:
    const juce::Image& faderCap (bool twoX);
    std::array<juce::Image, 2> caps;
};

//==============================================================================
// Segmented switch bound to a stepped parameter (a choice, or a bool for two
// segments). Segment i, counted from the left, selects value i.
class SegmentSwitch final : public juce::Component
{
public:
    SegmentSwitch (juce::RangedAudioParameter& param, juce::StringArray segmentLabels,
                   const juce::String& title, const juce::String& description);

    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override;
    int getIndex() const noexcept { return current; }

private:
    void select (int index);
    juce::Rectangle<float> segmentBounds (int index) const;

    juce::ParameterAttachment attachment;
    juce::StringArray labels;
    int current = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SegmentSwitch)
};

//==============================================================================
// A latching key with an LED, bound to a bool parameter (EQ, Bypass); it sits in
// its pocket in the faceplate.
class LedToggle final : public juce::Button
{
public:
    LedToggle (const juce::String& caption, const juce::String& subCaption, juce::Colour ledColour);
    void paintButton (juce::Graphics&, bool highlighted, bool down) override;
private:
    juce::String sub;
    juce::Colour led;
};

//==============================================================================
// Horizontal fader with a detent: values within 0.3 dB of `detent` snap to it.
class DetentSlider final : public juce::Slider
{
public:
    explicit DetentSlider (double detentValue) : detent (detentValue) {}
    double snapValue (double attemptedValue, DragMode) override
    {
        return std::abs (attemptedValue - detent) < 0.3 ? detent : attemptedValue;
    }
private:
    double detent;
};

//==============================================================================
// Opens and closes the sidechain fold-out; its caption shows the key.
class FoldButton final : public juce::Button
{
public:
    FoldButton();
    void paintButton (juce::Graphics&, bool highlighted, bool down) override;
    juce::String caption;
};

//==============================================================================
// The rendered chain with the live glow, composed in linear light.
class HeroView final : public juce::Component
{
public:
    HeroView();
    ~HeroView() override;

    // metal, winding temperature (°C), drive (dB): repaints only what changed
    void setState (int metal, double tempC, double driveDb);
    void paint (juce::Graphics&) override;

    // compose one level now, off-screen; returns its frame (tests, snapshots, timing)
    const juce::Image& composeForTest (bool twoX, int metal, double tempC);

    // the winding's glow gain: added radiance = kGain * brightness(T) * colour(T) * glow layer
    static constexpr float kGain = 1.9f;

private:
    struct Level;
    Level& level (bool twoX);
    void prepareMetal (Level&, int metal);
    void compose (Level&, double tempC);
    void drawCallouts (juce::Graphics&);

    std::array<std::unique_ptr<Level>, 2> levels;
    int metal = 2;
    double tempC = 25.0, driveDb = 0.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (HeroView)
};

//==============================================================================
// The sidechain fold-out, over the hero: key, listen, high-pass, low-pass, bell.
class SidechainPanel final : public juce::Component
{
public:
    explicit SidechainPanel (Superalloy3AudioProcessor&);
    ~SidechainPanel() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void setMeter (float grDb, bool keyPresent, bool external);

private:
    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    Superalloy3AudioProcessor& proc;
    SegmentSwitch key, listen, hpSlope, lpSlope;
    juce::Slider hpFreq, lpFreq, bellFreq, bellGain, bellQ;
    std::unique_ptr<SliderAttachment> hpFreqAtt, lpFreqAtt, bellFreqAtt, bellGainAtt, bellQAtt;
    float gr = 0.0f;
    bool keyIn = false, keyExternal = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SidechainPanel)
};

//==============================================================================
// Everything at its logical size (1000 x 640); the editor scales it.
class EditorCanvas final : public juce::Component
{
public:
    explicit EditorCanvas (Superalloy3AudioProcessor&);
    ~EditorCanvas() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    void tick();                                      // meters and glow, from the editor's timer
    void setMetersForSnapshot (float grDb, float tempC, bool openSidechain);
    HeroView& getHero() noexcept { return hero; }

private:
    void updateFoldCaption();
    void paintGainReduction (juce::Graphics&);
    const juce::Image& plate (bool twoX);

    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;
    juce::SharedResourcePointer<s3ui::FontSet> fonts;        // first: outlives every child
    Superalloy3AudioProcessor& processorRef;
    SuperalloyLookAndFeel lnf;
    std::array<juce::Image, 2> plates;

    juce::ComboBox metalBox;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> metalAttachment;
    LedToggle eqButton, bypassButton;
    std::unique_ptr<ButtonAttachment> eqAttachment, bypassAttachment;
    DetentSlider driveSlider { 0.0 }, outputSlider { 0.0 };
    std::unique_ptr<SliderAttachment> driveAttachment, outputAttachment;
    std::unique_ptr<juce::Label> driveReadout, outputReadout;   // the display windows: click to type
    HeroView hero;
    FoldButton fold;
    SidechainPanel sidechain;

    std::atomic<float>* metalParam = nullptr;
    std::atomic<float>* keyParam = nullptr;
    std::atomic<float>* driveParam = nullptr;
    float grShown = 0.0f, grHold = 0.0f, tempShown = 25.0f;
    int holdTicks = 0;
    bool keyPresent = false, snapshotMode = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (EditorCanvas)
};

//==============================================================================
class Superalloy3AudioProcessorEditor final : public juce::AudioProcessorEditor,
                                              private juce::Timer
{
public:
    explicit Superalloy3AudioProcessorEditor (Superalloy3AudioProcessor&);
    ~Superalloy3AudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    static constexpr int kWidth = 1000, kHeight = 640;
    static constexpr int kMinWidth = 700, kMaxWidth = 1600;

    // incandescence of the winding at a temperature (°C), for text and swatches
    static juce::Colour glowColour (double tempC);

    void setMetersForSnapshot (float grDb, float tempC, bool openSidechain) { canvas.setMetersForSnapshot (grDb, tempC, openSidechain); }
    HeroView& getHero() noexcept { return canvas.getHero(); }

private:
    void timerCallback() override;

    Superalloy3AudioProcessor& processorRef;
    EditorCanvas canvas;
    bool sizeRestored = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Superalloy3AudioProcessorEditor)
};
