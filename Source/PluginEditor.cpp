/*
  ==============================================================================
    Superalloy 3 — PluginEditor.cpp
  ==============================================================================
*/
#include "PluginEditor.h"
#include "InconelTexture.h"

namespace
{
    const juce::Colour kPanel        (0xb0121418);
    const juce::Colour kPanelSolid   (0xff16181c);
    const juce::Colour kPanelEdge    (0x60ffffff);
    const juce::Colour kEngraving    (0xd0101114);
    const juce::Colour kTextBright   (0xfff4efe6);
    const juce::Colour kTextDim      (0xffb9b0a2);
    const juce::Colour kTemperLight  (0xff8a6a3c);   // straw-bronze heat tint
    const juce::Colour kTemperDark   (0xff5a3f6e);   // violet heat tint
    const juce::Colour kGreen        (0xff4f9a5c);
    const juce::Colour kAmber        (0xffd29a34);
    const juce::Colour kDullRed      (0xff7a160b);
    const juce::Colour kCherry       (0xffc0240f);
    const juce::Colour kOrange       (0xfff06a18);

    juce::Font font (float size, float kerning = 0.0f)
    {
        return juce::Font (juce::FontOptions (size)).withExtraKerningFactor (kerning);
    }

    juce::String minusOrPlus (double v)
    {
        return v < 0.0 ? juce::String::fromUTF8 ("\xE2\x88\x92") : juce::String ("+");
    }

    juce::String withThousands (long long v)
    {
        auto s = juce::String (v);
        for (int i = s.length() - 3; i > 0; i -= 3)
            s = s.substring (0, i) + "," + s.substring (i);
        return s;
    }

    juce::String kvText (double kv)
    {
        return juce::String (kv, kv >= 100.0 ? 1 : 2) + " kV";
    }

    juce::String degreesText (double c)
    {
        return juce::String (juce::roundToInt (c)) + juce::String::fromUTF8 (" \xC2\xB0" "C");
    }

    void panel (juce::Graphics& g, juce::Rectangle<float> r, float radius, juce::Colour fill = kPanel)
    {
        g.setColour (fill);
        g.fillRoundedRectangle (r, radius);
        g.setColour (kPanelEdge);
        g.drawRoundedRectangle (r, radius, 1.0f);
    }
}

//==============================================================================
SuperalloyLookAndFeel::SuperalloyLookAndFeel()
{
    setColour (juce::ComboBox::textColourId,              kTextBright);
    setColour (juce::ComboBox::arrowColourId,             juce::Colour (0xffe8dcc4));
    setColour (juce::PopupMenu::backgroundColourId,       juce::Colour (0xf01b1d22));
    setColour (juce::PopupMenu::textColourId,             juce::Colour (0xffe9e4da));
    setColour (juce::PopupMenu::highlightedBackgroundColourId, juce::Colour (0xff6a4a7a));
    setColour (juce::PopupMenu::highlightedTextColourId,  juce::Colours::white);
}

void SuperalloyLookAndFeel::drawComboBox (juce::Graphics& g, int width, int height, bool,
                                          int, int, int, int, juce::ComboBox& box)
{
    const auto r = juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height).reduced (0.5f);
    panel (g, r, 6.0f);

    const float ax = (float) width - 22.0f, ay = (float) height * 0.5f;
    juce::Path p;
    p.addTriangle (ax - 5.0f, ay - 2.5f, ax + 5.0f, ay - 2.5f, ax, ay + 3.5f);
    g.setColour (box.findColour (juce::ComboBox::arrowColourId));
    g.fillPath (p);
}

juce::Font SuperalloyLookAndFeel::getComboBoxFont (juce::ComboBox&)
{
    return font (16.0f);
}

void SuperalloyLookAndFeel::positionComboBoxText (juce::ComboBox& box, juce::Label& label)
{
    label.setBounds (12, 1, box.getWidth() - 40, box.getHeight() - 2);
    label.setFont (getComboBoxFont (box));
    label.setJustificationType (juce::Justification::centredLeft);
}

juce::Font SuperalloyLookAndFeel::getPopupMenuFont()
{
    return font (15.0f);
}

// Track: a recessed slot. Drive's slot carries the three zones; Output fills from
// 0 dB to the thumb; the sidechain controls fill from the left. Thumb: a machined pill.
void SuperalloyLookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height,
                                              float sliderPos, float, float,
                                              juce::Slider::SliderStyle, juce::Slider& slider)
{
    const bool zones = slider.getProperties().contains ("zones");
    const bool fromZero = slider.getProperties().contains ("fromZero");
    const float cy = (float) y + (float) height * 0.5f;
    const float th = zones ? 8.0f : 4.0f;
    const juce::Rectangle<float> track ((float) x, cy - th * 0.5f, (float) width, th);

    g.setColour (kPanel);
    g.fillRoundedRectangle (track.expanded (2.0f), th * 0.5f + 2.0f);
    g.setColour (juce::Colour (0x28ffffff));
    g.drawRoundedRectangle (track.expanded (2.0f), th * 0.5f + 2.0f, 1.0f);

    if (zones)
    {
        const float x0 = (float) slider.getPositionOfValue (0.0);
        const float x12 = (float) slider.getPositionOfValue (12.0);
        const float x18 = (float) slider.getPositionOfValue (18.0);
        juce::Path clip;
        clip.addRoundedRectangle (track, th * 0.5f);
        juce::Graphics::ScopedSaveState save (g);
        g.reduceClipRegion (clip);
        g.setColour (kGreen.withAlpha (0.9f));
        g.fillRect (track.withRight (x0));
        g.setColour (kAmber.withAlpha (0.9f));
        g.fillRect (track.withLeft (x0).withRight (x12));
        juce::ColourGradient heat (kDullRed, x12, cy, kOrange, track.getRight(), cy, false);
        heat.addColour ((x18 - x12) / juce::jmax (1.0f, track.getRight() - x12), kCherry);
        g.setGradientFill (heat);
        g.fillRect (track.withLeft (x12));
        g.setColour (juce::Colour (0x50000000));
        g.fillRect (juce::Rectangle<float> (x0 - 0.5f, track.getY(), 1.0f, th));
        g.fillRect (juce::Rectangle<float> (x12 - 0.5f, track.getY(), 1.0f, th));
    }
    else
    {
        const float from = fromZero ? (float) slider.getPositionOfValue (0.0) : track.getX();
        const auto fill = juce::Rectangle<float>::leftTopRightBottom (juce::jmin (from, sliderPos), track.getY(),
                                                                      juce::jmax (from, sliderPos), track.getBottom());
        juce::ColourGradient grad (kTemperLight, track.getX(), cy, kTemperDark, track.getRight(), cy, false);
        g.setGradientFill (grad);
        g.fillRoundedRectangle (fill, th * 0.5f);
    }

    // thumb
    const float tw = zones ? 12.0f : 10.0f, thh = zones ? 24.0f : 18.0f;
    const juce::Rectangle<float> thumb (sliderPos - tw * 0.5f, cy - thh * 0.5f, tw, thh);
    juce::ColourGradient metal (juce::Colour (0xffe9e3d8), thumb.getX(), thumb.getY(),
                                juce::Colour (0xff6f6a63), thumb.getRight(), thumb.getBottom(), false);
    g.setColour (juce::Colour (0x60000000));
    g.fillRoundedRectangle (thumb.translated (0.0f, 1.5f), tw * 0.5f);
    g.setGradientFill (metal);
    g.fillRoundedRectangle (thumb, tw * 0.5f);
    g.setColour (juce::Colour (0xa0201c18));
    g.drawRoundedRectangle (thumb.reduced (0.5f), tw * 0.5f, 1.0f);
    g.fillRect (juce::Rectangle<float> (sliderPos - 0.5f, thumb.getY() + 4.0f, 1.0f, thumb.getHeight() - 8.0f));
    if (slider.hasKeyboardFocus (false))
    {
        g.setColour (juce::Colour (0x80e8dcc4));
        g.drawRoundedRectangle (thumb.expanded (2.5f), tw * 0.5f + 2.5f, 1.0f);
    }
}

//==============================================================================
SegmentSwitch::SegmentSwitch (juce::RangedAudioParameter& param, juce::StringArray segmentLabels,
                              const juce::String& title, const juce::String& description, float size)
    : attachment (param, [this] (float v) { current = juce::jlimit (0, labels.size() - 1, (int) std::lround (v)); repaint(); }),
      labels (std::move (segmentLabels)), fontSize (size)
{
    jassert (labels.size() >= 2);
    setTitle (title);
    setDescription (description);
    setWantsKeyboardFocus (true);
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
    attachment.sendInitialUpdate();
}

void SegmentSwitch::select (int index)
{
    index = juce::jlimit (0, labels.size() - 1, index);
    if (index != current)
        attachment.setValueAsCompleteGesture ((float) index);
}

juce::Rectangle<float> SegmentSwitch::segmentBounds (int index) const
{
    const auto inner = getLocalBounds().toFloat().reduced (3.5f);
    const float w = inner.getWidth() / (float) labels.size();
    return { inner.getX() + w * (float) index, inner.getY(), w, inner.getHeight() };
}

void SegmentSwitch::mouseUp (const juce::MouseEvent& e)
{
    if (getLocalBounds().contains (e.getPosition()))
        select (juce::jlimit (0, labels.size() - 1, (int) ((float) e.x * (float) labels.size() / (float) getWidth())));
}

bool SegmentSwitch::keyPressed (const juce::KeyPress& k)
{
    if (k == juce::KeyPress::leftKey)  { select (current - 1); return true; }
    if (k == juce::KeyPress::rightKey) { select (current + 1); return true; }
    if (k == juce::KeyPress::homeKey)  { select (0); return true; }
    if (k == juce::KeyPress::endKey)   { select (labels.size() - 1); return true; }
    if (k == juce::KeyPress::spaceKey || k == juce::KeyPress::returnKey) { select ((current + 1) % labels.size()); return true; }
    return false;
}

void SegmentSwitch::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat().reduced (0.5f);
    const float radius = r.getHeight() * 0.5f;

    g.setColour (kPanel);
    g.fillRoundedRectangle (r, radius);

    const auto seg = segmentBounds (current);
    juce::ColourGradient grad (kTemperLight.withAlpha (0.92f), seg.getX(), seg.getY(),
                               kTemperDark.withAlpha (0.92f), seg.getRight(), seg.getBottom(), false);
    g.setGradientFill (grad);
    g.fillRoundedRectangle (seg, seg.getHeight() * 0.5f);
    g.setColour (juce::Colour (0x40ffffff));
    g.drawRoundedRectangle (seg.reduced (0.5f), seg.getHeight() * 0.5f, 1.0f);

    g.setColour (kPanelEdge);
    g.drawRoundedRectangle (r, radius, 1.0f);
    if (hasKeyboardFocus (false))
    {
        g.setColour (juce::Colour (0x80e8dcc4));
        g.drawRoundedRectangle (r.expanded (2.0f), radius + 2.0f, 1.0f);
    }

    g.setFont (font (fontSize, fontSize >= 13.0f ? 0.22f : 0.12f));
    for (int i = 0; i < labels.size(); ++i)
    {
        g.setColour (i == current ? kTextBright : kTextDim);
        g.drawText (labels[i], segmentBounds (i).toNearestInt(), juce::Justification::centred);
    }
}

//==============================================================================
FoldButton::FoldButton() : juce::Button ("Sidechain")
{
    setTitle ("Sidechain");
    setDescription ("Opens the sidechain: key source, SC listen, high-pass, low-pass and bell");
    setClickingTogglesState (true);
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
    setWantsKeyboardFocus (true);
}

void FoldButton::paintButton (juce::Graphics& g, bool highlighted, bool)
{
    const auto r = getLocalBounds().toFloat().reduced (0.5f);
    const float radius = r.getHeight() * 0.5f;
    if (getToggleState())
    {
        juce::ColourGradient grad (kTemperLight.withAlpha (0.92f), r.getX(), r.getY(),
                                   kTemperDark.withAlpha (0.92f), r.getRight(), r.getBottom(), false);
        g.setGradientFill (grad);
        g.fillRoundedRectangle (r, radius);
    }
    else
    {
        g.setColour (highlighted ? kPanel.brighter (0.15f) : kPanel);
        g.fillRoundedRectangle (r, radius);
    }
    g.setColour (kPanelEdge);
    g.drawRoundedRectangle (r, radius, 1.0f);
    if (hasKeyboardFocus (false))
    {
        g.setColour (juce::Colour (0x80e8dcc4));
        g.drawRoundedRectangle (r.expanded (2.0f), radius + 2.0f, 1.0f);
    }
    g.setColour (kTextBright);
    g.setFont (font (12.0f, 0.16f));
    g.drawText (caption, getLocalBounds().reduced (12, 0), juce::Justification::centred);
}

//==============================================================================
SidechainPanel::SidechainPanel (Superalloy3AudioProcessor& p)
    : proc (p),
      key     (*p.apvts.getParameter ("key"),      { "INTERNAL", "EXTERNAL" }, "Key", "Key source: Internal (the main input) or External (the sidechain input)", 11.0f),
      listen  (*p.apvts.getParameter ("listen"),   { "OFF", "ON" }, "SC Listen", "SC Listen: hear the filtered key in place of the output", 11.0f),
      hpSlope (*p.apvts.getParameter ("hp_slope"), { "OFF", "12", "18", "24" }, "SC high-pass slope", "Sidechain high-pass: off, or 12, 18 or 24 dB per octave", 11.0f),
      lpSlope (*p.apvts.getParameter ("lp_slope"), { "OFF", "12", "18", "24" }, "SC low-pass slope", "Sidechain low-pass: off, or 12, 18 or 24 dB per octave", 11.0f)
{
    for (auto* c : { &key, &listen, &hpSlope, &lpSlope })
        addAndMakeVisible (*c);

    auto setup = [this] (juce::Slider& s, const juce::String& title)
    {
        s.setSliderStyle (juce::Slider::LinearHorizontal);
        s.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        s.setTitle (title);
        s.onValueChange = [this] { repaint(); };
        addAndMakeVisible (s);
    };
    setup (hpFreq, "SC high-pass frequency");
    setup (lpFreq, "SC low-pass frequency");
    setup (bellFreq, "SC bell frequency");
    setup (bellGain, "SC bell gain");
    setup (bellQ, "SC bell Q");
    bellGain.getProperties().set ("fromZero", true);

    hpFreqAtt   = std::make_unique<SliderAttachment> (proc.apvts, "hp_freq", hpFreq);
    lpFreqAtt   = std::make_unique<SliderAttachment> (proc.apvts, "lp_freq", lpFreq);
    bellFreqAtt = std::make_unique<SliderAttachment> (proc.apvts, "bell_freq", bellFreq);
    bellGainAtt = std::make_unique<SliderAttachment> (proc.apvts, "bell_gain", bellGain);
    bellQAtt    = std::make_unique<SliderAttachment> (proc.apvts, "bell_q", bellQ);
    hpFreq.setDoubleClickReturnValue (true, 80.0);
    lpFreq.setDoubleClickReturnValue (true, 12000.0);
    bellFreq.setDoubleClickReturnValue (true, 1000.0);
    bellGain.setDoubleClickReturnValue (true, 0.0);
    bellQ.setDoubleClickReturnValue (true, 1.0);

    setTitle ("Sidechain");
}

SidechainPanel::~SidechainPanel()
{
    hpFreqAtt.reset(); lpFreqAtt.reset(); bellFreqAtt.reset(); bellGainAtt.reset(); bellQAtt.reset();
}

void SidechainPanel::setMeter (float grDb, bool keyPresent, bool external)
{
    if (std::abs (grDb - gr) > 0.004f || keyPresent != keyIn || external != keyExternal)
    {
        gr = grDb; keyIn = keyPresent; keyExternal = external;
        repaint (getLocalBounds().removeFromTop (24));
    }
}

void SidechainPanel::resized()
{
    key.setBounds (88, 26, 212, 24);
    listen.setBounds (380, 26, 148, 24);
    hpSlope.setBounds (88, 54, 212, 24);
    hpFreq.setBounds (304, 54, 168, 24);
    lpSlope.setBounds (88, 82, 212, 24);
    lpFreq.setBounds (304, 82, 168, 24);
    bellFreq.setBounds (84, 110, 112, 24);
    bellGain.setBounds (250, 110, 104, 24);
    bellQ.setBounds (410, 110, 70, 24);
}

void SidechainPanel::paint (juce::Graphics& g)
{
    panel (g, getLocalBounds().toFloat().reduced (0.5f), 8.0f, kPanelSolid);

    g.setFont (font (12.0f, 0.25f));
    g.setColour (kTextBright);
    g.drawText ("SIDECHAIN", 14, 4, 200, 18, juce::Justification::centredLeft);
    g.setFont (font (12.0f, 0.08f));
    g.drawText ("GR " + juce::String (gr, 2) + " dB", getWidth() - 214, 4, 200, 18, juce::Justification::centredRight);
    if (keyExternal && ! keyIn)
    {
        g.setColour (kAmber);
        g.drawText ("NO SIDECHAIN INPUT", 160, 4, 220, 18, juce::Justification::centred);
    }

    g.setFont (font (11.0f, 0.16f));
    g.setColour (kTextDim);
    g.drawText ("KEY",       14, 26, 70, 24, juce::Justification::centredLeft);
    g.drawText ("LISTEN",   316, 26, 60, 24, juce::Justification::centredLeft);
    g.drawText ("HIGH-PASS", 14, 54, 74, 24, juce::Justification::centredLeft);
    g.drawText ("LOW-PASS",  14, 82, 74, 24, juce::Justification::centredLeft);
    g.drawText ("BELL",      14, 110, 70, 24, juce::Justification::centredLeft);

    auto value = [&] (const char* id) { return proc.apvts.getParameter (id)->getCurrentValueAsText(); };
    g.setFont (font (11.5f, 0.04f));
    g.setColour (kTextBright);
    g.drawText (value ("hp_freq"),   474, 54, 60, 24, juce::Justification::centredLeft);
    g.drawText (value ("lp_freq"),   474, 82, 60, 24, juce::Justification::centredLeft);
    g.drawText (value ("bell_freq"), 198, 110, 50, 24, juce::Justification::centredLeft);
    g.drawText (value ("bell_gain"), 356, 110, 54, 24, juce::Justification::centredLeft);
    g.drawText ("Q " + value ("bell_q"), 482, 110, 54, 24, juce::Justification::centredLeft);
}

//==============================================================================
juce::Colour Superalloy3AudioProcessorEditor::glowColour (double tempC)
{
    // forging colours of hot metal; invisible below the Draper point's approach
    struct Stop { double c; juce::uint32 rgb; float alpha; };
    static constexpr Stop stops[] = {
        { 480.0, 0xff2a0603, 0.00f }, { 525.0, 0xff4a0b06, 0.30f }, { 600.0, 0xff6e1208, 0.45f },
        { 700.0, 0xff94190b, 0.58f }, { 800.0, 0xffc0240f, 0.70f }, { 900.0, 0xffe03a12, 0.80f },
        { 1000.0, 0xfff05a14, 0.87f }, { 1100.0, 0xffff7a1a, 0.93f }, { 1200.0, 0xffffa030, 0.97f },
        { 1300.0, 0xffffc060, 1.00f }, { 1400.0, 0xffffe0a0, 1.00f } };
    if (tempC <= stops[0].c) return juce::Colours::transparentBlack;
    for (size_t i = 1; i < std::size (stops); ++i)
        if (tempC <= stops[i].c)
        {
            const float f = (float) ((tempC - stops[i - 1].c) / (stops[i].c - stops[i - 1].c));
            const auto c = juce::Colour (stops[i - 1].rgb).interpolatedWith (juce::Colour (stops[i].rgb), f);
            return c.withAlpha (stops[i - 1].alpha + f * (stops[i].alpha - stops[i - 1].alpha));
        }
    return juce::Colour (stops[std::size (stops) - 1].rgb);
}

Superalloy3AudioProcessorEditor::Superalloy3AudioProcessorEditor (Superalloy3AudioProcessor& p)
    : AudioProcessorEditor (&p), processorRef (p),
      bypass (*p.apvts.getParameter ("bypass"), { "OFF", "ON" }, "Bypass", "True bypass: On passes the input through untouched"),
      sidechain (p)
{
    setLookAndFeel (&lnf);
    background = superalloy::texture::renderHeatTintedInconel (kWidth, kHeight);
    metalParam = p.apvts.getRawParameterValue ("metal");
    keyParam = p.apvts.getRawParameterValue ("key");

    metalBox.addItemList (Superalloy3AudioProcessor::metalNames(), 1);
    metalBox.setTitle ("Metal");
    metalBox.setTooltip ("Metal");
    addAndMakeVisible (metalBox);
    metalAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (processorRef.apvts, "metal", metalBox);

    for (auto* s : { static_cast<juce::Slider*> (&driveSlider), static_cast<juce::Slider*> (&outputSlider) })
    {
        s->setSliderStyle (juce::Slider::LinearHorizontal);
        s->setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        s->onValueChange = [this] { repaint(); };
        addAndMakeVisible (*s);
    }
    driveSlider.setTitle ("Drive");
    driveSlider.setDescription ("Drive: the step-up ratio. 0 dB = ONSET, first touch of compression on a steady 0 dBFS sine");
    driveSlider.getProperties().set ("zones", true);
    outputSlider.setTitle ("Output");
    outputSlider.getProperties().set ("fromZero", true);
    driveAttachment = std::make_unique<SliderAttachment> (processorRef.apvts, "drive", driveSlider);
    outputAttachment = std::make_unique<SliderAttachment> (processorRef.apvts, "output", outputSlider);
    driveSlider.setDoubleClickReturnValue (true, 0.0);
    outputSlider.setDoubleClickReturnValue (true, 0.0);

    addAndMakeVisible (bypass);
    addAndMakeVisible (fold);
    fold.onClick = [this] { sidechain.setVisible (fold.getToggleState()); updateFoldCaption(); };
    addChildComponent (sidechain);
    updateFoldCaption();

    setResizable (false, false);
    setSize (kWidth, kHeight);
    startTimerHz (30);
}

Superalloy3AudioProcessorEditor::~Superalloy3AudioProcessorEditor()
{
    stopTimer();
    metalAttachment.reset();
    driveAttachment.reset();
    outputAttachment.reset();
    setLookAndFeel (nullptr);
}

void Superalloy3AudioProcessorEditor::updateFoldCaption()
{
    const bool external = keyParam->load() >= 0.5f;
    if (fold.getToggleState())
        fold.caption = juce::String::fromUTF8 ("CLOSE \xE2\x96\xB4");
    else
        fold.caption = juce::String::fromUTF8 (external ? (keyPresent ? "KEY EXTERNAL \xE2\x96\xBE" : "KEY EXT \xC2\xB7 NO INPUT \xE2\x96\xBE")
                                                        : "KEY INTERNAL \xE2\x96\xBE");
    fold.repaint();
}

void Superalloy3AudioProcessorEditor::setMetersForSnapshot (float grDb, float tempC, bool openSidechain)
{
    grShown = grDb; tempShown = tempC;
    fold.setToggleState (openSidechain, juce::dontSendNotification);
    sidechain.setVisible (openSidechain);
    sidechain.setMeter (grDb, keyPresent, keyParam->load() >= 0.5f);
    updateFoldCaption();
    repaint();
}

void Superalloy3AudioProcessorEditor::timerCallback()
{
    const float gr = processorRef.takeGainReductionPeak();
    const float t = processorRef.windingTemperature();
    const bool kp = processorRef.externalKeyPresent();
    const bool changed = std::abs (gr - grShown) > 0.004f || std::abs (t - tempShown) > 0.25f || kp != keyPresent;
    grShown = gr; tempShown = t;
    if (kp != keyPresent) { keyPresent = kp; updateFoldCaption(); }
    sidechain.setMeter (gr, keyPresent, keyParam->load() >= 0.5f);
    if (changed)
        repaint();
}

void Superalloy3AudioProcessorEditor::paint (juce::Graphics& g)
{
    g.drawImageAt (background, 0, 0);

    const int metal = juce::jlimit (0, s3::kNumMetals - 1, (int) std::lround (metalParam->load()));
    const bool superconductor = s3::isSuperconductor (metal);
    const double drive = processorRef.apvts.getRawParameterValue ("drive")->load();
    const auto winding = juce::Rectangle<float> (284.0f, 150.0f, 256.0f, 54.0f);
    const auto emblem = juce::Rectangle<float> (winding.getX() + 10.0f, winding.getY() + 7.0f, 40.0f, 40.0f);

    // the transformer's light on the face
    const auto glow = glowColour (superconductor ? 25.0 : (double) tempShown);
    if (glow.getAlpha() > 0)
    {
        juce::ColourGradient halo (glow.withMultipliedAlpha (0.55f), emblem.getCentreX(), emblem.getCentreY(),
                                   glow.withAlpha (0.0f), emblem.getCentreX() + 300.0f, emblem.getCentreY(), true);
        g.setGradientFill (halo);
        g.fillRect (getLocalBounds());
    }

    // engraved titles
    g.setColour (kEngraving);
    g.setFont (font (13.0f, 0.25f));
    g.drawText ("METAL", 20, 14, 200, 18, juce::Justification::centredLeft);
    g.drawText ("BYPASS", 390, 14, 150, 18, juce::Justification::centredLeft);
    g.drawText ("DRIVE", 20, 72, 120, 20, juce::Justification::centredLeft);
    g.drawText ("OUTPUT", 20, 208, 120, 20, juce::Justification::centredLeft);
    g.drawText ("SIDECHAIN", 390, 208, 150, 20, juce::Justification::centredLeft);

    // Drive: dB, the bus voltage at 0 dBFS, the step-up
    {
        const auto r = juce::Rectangle<float> (236.0f, 71.0f, 304.0f, 21.0f);
        panel (g, r, r.getHeight() * 0.5f);
        g.setColour (kTextBright);
        g.setFont (font (12.5f, 0.06f));
        const auto text = processorRef.apvts.getParameter ("drive")->getCurrentValueAsText()
                        + juce::String::fromUTF8 ("   \xC2\xB7   ") + kvText (s3::drive::kilovoltsAt0dBFS (drive))
                        + juce::String::fromUTF8 ("   \xC2\xB7   STEP-UP 1:") + withThousands (std::llround (s3::drive::stepUpRatio (drive)));
        g.drawText (text, r.toNearestInt().reduced (10, 0), juce::Justification::centred);
    }

    // zone words under the Drive track
    {
        const float x0 = (float) driveSlider.getX() + (float) driveSlider.getPositionOfValue (0.0);
        const float x12 = (float) driveSlider.getX() + (float) driveSlider.getPositionOfValue (12.0);
        const float xl = (float) driveSlider.getX() + (float) driveSlider.getPositionOfValue (s3::drive::kMinDb);
        const float xr = (float) driveSlider.getX() + (float) driveSlider.getPositionOfValue (s3::drive::kMaxDb);
        const float y = (float) driveSlider.getBottom() + 1.0f;
        g.setColour (kEngraving);
        g.setFont (font (10.5f, 0.3f));
        g.drawText ("GREEN", juce::Rectangle<float> (xl, y, x0 - xl, 13.0f), juce::Justification::centred);
        g.drawText ("VERGE", juce::Rectangle<float> (x0, y, x12 - x0, 13.0f), juce::Justification::centred);
        g.drawText ("GLOW", juce::Rectangle<float> (x12, y, xr - x12, 13.0f), juce::Justification::centred);
        g.setColour (kEngraving.withMultipliedAlpha (0.8f));
        g.setFont (font (9.5f, 0.12f));
        g.drawText ("ONSET", juce::Rectangle<float> (x0 - 30.0f, y, 60.0f, 13.0f), juce::Justification::centred);
        g.drawText ("+12", juce::Rectangle<float> (x12 - 20.0f, y, 40.0f, 13.0f), juce::Justification::centred);
    }

    // gain reduction and the zone the programme is in
    {
        const auto r = juce::Rectangle<float> (20.0f, 150.0f, 256.0f, 54.0f);
        panel (g, r, 8.0f);
        g.setFont (font (10.5f, 0.2f));
        g.setColour (kTextDim);
        g.drawText ("GAIN REDUCTION", (int) r.getX() + 12, (int) r.getY() + 6, 140, 14, juce::Justification::centredLeft);

        juce::String zone; juce::Colour zoneColour;
        if (superconductor)                        { zone = "NULL";  zoneColour = kTextDim; }
        else if (tempShown >= s3::temp::kDraperC)  { zone = "GLOW";  zoneColour = glowColour (juce::jmax (1000.0, (double) tempShown)).withAlpha (1.0f); }
        else if (grShown >= 0.1f)                  { zone = "VERGE"; zoneColour = kAmber; }
        else                                       { zone = "GREEN"; zoneColour = kGreen.brighter (0.3f); }
        g.setColour (zoneColour);
        g.setFont (font (11.5f, 0.3f));
        g.drawText (zone, (int) r.getRight() - 112, (int) r.getY() + 6, 100, 14, juce::Justification::centredRight);

        g.setColour (kTextBright);
        g.setFont (font (20.0f, 0.02f));
        g.drawText (juce::String (grShown, 2) + " dB", (int) r.getX() + 12, (int) r.getY() + 22, 96, 26, juce::Justification::centredLeft);

        const auto bar = juce::Rectangle<float> (r.getX() + 112.0f, r.getY() + 31.0f, r.getWidth() - 124.0f, 8.0f);
        g.setColour (juce::Colour (0x60000000));
        g.fillRoundedRectangle (bar, 3.0f);
        const float frac = juce::jlimit (0.0f, 1.0f, grShown / 24.0f);
        if (frac > 0.0f)
        {
            juce::ColourGradient grad (kAmber, bar.getX(), bar.getY(), kCherry, bar.getRight(), bar.getY(), false);
            g.setGradientFill (grad);
            g.fillRoundedRectangle (bar.withWidth (juce::jmax (2.0f, bar.getWidth() * frac)), 3.0f);
        }
        g.setColour (juce::Colour (0x90ffffff));
        g.setFont (font (8.5f));
        for (int db : { 6, 12, 18, 24 })
        {
            const float x = bar.getX() + bar.getWidth() * (float) db / 24.0f;
            g.fillRect (juce::Rectangle<float> (x - 0.5f, bar.getBottom() + 1.0f, 1.0f, 3.0f));
            g.drawText (juce::String (db), juce::Rectangle<float> (x - 12.0f, bar.getBottom() + 3.0f, 24.0f, 9.0f), juce::Justification::centred);
        }
    }

    // the winding: emblem lit by its temperature, temperature, gate (re-locked with heat)
    {
        panel (g, winding, 8.0f);
        // core
        g.setColour (juce::Colour (0xff4a4e55));
        g.fillRoundedRectangle (emblem, 3.0f);
        g.setColour (juce::Colour (0xff15171a));
        g.fillRoundedRectangle (emblem.reduced (9.0f, 7.0f), 1.5f);
        // windings on both legs
        const auto lit = glowColour (superconductor ? 25.0 : (double) tempShown);
        for (int side = 0; side < 2; ++side)
        {
            const auto w = juce::Rectangle<float> (side == 0 ? emblem.getX() - 2.0f : emblem.getRight() - 12.0f,
                                                   emblem.getY() + 8.0f, 14.0f, emblem.getHeight() - 16.0f);
            g.setColour (superconductor ? juce::Colour (0xff6d7a86) : juce::Colour (0xff6b4a2c));
            g.fillRoundedRectangle (w, 2.5f);
            if (lit.getAlpha() > 0)
            {
                g.setColour (lit);
                g.fillRoundedRectangle (w, 2.5f);
            }
            g.setColour (juce::Colour (0x50000000));
            for (float yy = w.getY() + 3.0f; yy < w.getBottom() - 2.0f; yy += 3.0f)
                g.fillRect (juce::Rectangle<float> (w.getX() + 1.0f, yy, w.getWidth() - 2.0f, 1.0f));
        }

        const float tx = emblem.getRight() + 12.0f;
        g.setFont (font (10.5f, 0.2f));
        g.setColour (kTextDim);
        g.drawText (superconductor ? juce::String::fromUTF8 ("WINDING  NbTi  0 \xCE\xA9") : juce::String ("WINDING"),
                    (int) tx, (int) winding.getY() + 6, 130, 14, juce::Justification::centredLeft);
        g.drawText ("GATE", (int) winding.getRight() - 102, (int) winding.getY() + 6, 90, 14, juce::Justification::centredRight);

        g.setColour (kTextBright);
        g.setFont (font (20.0f, 0.02f));
        g.drawText (degreesText (superconductor ? 25.0 : (double) tempShown), (int) tx, (int) winding.getY() + 22, 96, 26, juce::Justification::centredLeft);
        g.setFont (font (13.5f, 0.05f));
        const double kv = s3::gate::kilovolts (metal, (double) tempShown);
        g.drawText (superconductor ? juce::String ("NOT GATED") : minusOrPlus (kv) + kvText (std::abs (kv)),
                    (int) winding.getRight() - 112, (int) winding.getY() + 24, 100, 22, juce::Justification::centredRight);
    }

    // Output value
    {
        const auto r = juce::Rectangle<float> (234.0f, 208.0f, 86.0f, 20.0f);
        panel (g, r, r.getHeight() * 0.5f);
        g.setColour (kTextBright);
        g.setFont (font (12.0f, 0.04f));
        g.drawText (processorRef.apvts.getParameter ("output")->getCurrentValueAsText(), r.toNearestInt(), juce::Justification::centred);
    }

    // footer
    g.setColour (kEngraving);
    g.setFont (font (13.0f, 0.25f));
    g.drawText ("SUPERALLOY 3", 20, 272, 200, 18, juce::Justification::centredLeft);
    g.setFont (font (10.0f, 0.16f));
    const int os = processorRef.oversamplingFactor();
    g.drawText (juce::String::fromUTF8 ("FLUX COMPRESSOR  \xC2\xB7  ONSET 60 kV  \xC2\xB7  46.4 ms")
                    + (os > 1 ? juce::String::fromUTF8 ("  \xC2\xB7  ") + juce::String (os) + juce::String::fromUTF8 ("\xC3\x97 OS") : juce::String()),
                170, 272, 370, 18, juce::Justification::centredRight);

    // machined edge
    g.setColour (juce::Colour (0x40000000));
    g.drawRect (getLocalBounds(), 1);
}

void Superalloy3AudioProcessorEditor::resized()
{
    metalBox.setBounds (20, 34, 358, 34);
    bypass.setBounds (390, 35, 150, 32);
    driveSlider.setBounds (14, 96, 532, 32);
    outputSlider.setBounds (14, 230, 312, 30);
    fold.setBounds (390, 230, 150, 30);
    sidechain.setBounds (10, 72, 540, 140);
}
