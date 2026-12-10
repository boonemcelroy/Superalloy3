/*
  ==============================================================================
    Superalloy 3 — PluginEditor.h
    A heat-tinted Inconel face (560 × 300):
      METAL dropdown and BYPASS switch on the top row;
      DRIVE, a wide slider whose track carries the three zones — GREEN below
      ONSET (no compression), VERGE up to +12 dB (compressing, below a visible
      glow), GLOW above (dull red at +12, cherry near +18, orange near +24 on a
      steady 0 dBFS sine) — with the bus voltage and step-up beside it;
      the readouts: gain reduction with the zone the programme is actually in,
      and the winding (a transformer emblem lit by the winding temperature as a
      blackbody, the temperature, the gate voltage re-locked to that heat);
      OUTPUT and the SIDECHAIN fold-out button on the bottom row.
    The SIDECHAIN fold-out: Key (Internal / External), SC Listen, high-pass and
    low-pass (Off / 12 / 18 / 24 dB/oct with frequency), and a peaking bell
    (frequency, gain, Q).
  ==============================================================================
*/
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"

class SuperalloyLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    SuperalloyLookAndFeel();
    void drawComboBox (juce::Graphics&, int width, int height, bool isButtonDown,
                       int buttonX, int buttonY, int buttonW, int buttonH, juce::ComboBox&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override;
    void positionComboBoxText (juce::ComboBox&, juce::Label&) override;
    juce::Font getPopupMenuFont() override;
    void drawLinearSlider (juce::Graphics&, int x, int y, int width, int height,
                           float sliderPos, float minSliderPos, float maxSliderPos,
                           juce::Slider::SliderStyle, juce::Slider&) override;
    int getSliderThumbRadius (juce::Slider&) override { return 7; }
};

//==============================================================================
// Segmented switch bound to a stepped parameter (a choice, or a bool for two
// segments). Segment i, counted from the left, selects value i.
class SegmentSwitch final : public juce::Component
{
public:
    SegmentSwitch (juce::RangedAudioParameter& param, juce::StringArray segmentLabels,
                   const juce::String& title, const juce::String& description, float fontSize = 13.0f);

    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override;
    int getIndex() const noexcept { return current; }

private:
    void select (int index);
    juce::Rectangle<float> segmentBounds (int index) const;

    juce::ParameterAttachment attachment;
    juce::StringArray labels;
    float fontSize;
    int current = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SegmentSwitch)
};

//==============================================================================
// Horizontal slider with a detent: values within ±0.3 of `detent` snap to it.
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
// Toggle that opens and closes the sidechain fold-out; its caption shows the key.
class FoldButton final : public juce::Button
{
public:
    FoldButton();
    void paintButton (juce::Graphics&, bool highlighted, bool down) override;
    juce::String caption;
};

//==============================================================================
// The fold-out panel for the open sidechain.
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
class Superalloy3AudioProcessorEditor final : public juce::AudioProcessorEditor,
                                              private juce::Timer
{
public:
    explicit Superalloy3AudioProcessorEditor (Superalloy3AudioProcessor&);
    ~Superalloy3AudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    static constexpr int kWidth = 560, kHeight = 300;

    // incandescence of the winding: colour and opacity at a temperature (°C)
    static juce::Colour glowColour (double tempC);

    // meter values for an off-screen snapshot (normally fed by the timer)
    void setMetersForSnapshot (float grDb, float tempC, bool openSidechain);

private:
    void timerCallback() override;
    void updateFoldCaption();

    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    Superalloy3AudioProcessor& processorRef;
    SuperalloyLookAndFeel lnf;
    juce::Image background;

    juce::ComboBox metalBox;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> metalAttachment;
    DetentSlider driveSlider { 0.0 }, outputSlider { 0.0 };
    std::unique_ptr<SliderAttachment> driveAttachment, outputAttachment;
    SegmentSwitch bypass;
    FoldButton fold;
    SidechainPanel sidechain;

    std::atomic<float>* metalParam = nullptr;
    std::atomic<float>* keyParam = nullptr;
    float grShown = 0.0f, tempShown = 25.0f;
    bool keyPresent = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Superalloy3AudioProcessorEditor)
};
