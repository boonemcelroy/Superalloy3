/*
  ==============================================================================
    Superalloy 3 — PluginEditor.cpp (v0.2)
  ==============================================================================
*/
#include "PluginEditor.h"
#include "BinaryData.h"
#include "BlackbodyTable.h"
#include "HeroLayout.h"
#include "PanelLayout.h"
#include <climits>

#ifndef SUPERALLOY3_VERSION
 #define SUPERALLOY3_VERSION "dev"
#endif

namespace
{
    namespace panel = s3::panel;

    const juce::Colour kText      (0xffece6da);
    const juce::Colour kTextDim   (0xff9c968c);
    const juce::Colour kTextFaint (0xff66625c);
    const juce::Colour kShadow    (0xc0000000);
    const juce::Colour kAmber     (0xffffae3a);
    const juce::Colour kOrange    (0xffff7a1e);
    const juce::Colour kRed       (0xffff3b1f);
    const juce::Colour kGreen     (0xff58c46c);
    const juce::Colour kGlass     (0xf00c0d0f);

    juce::Rectangle<int> toRect (panel::Rect r) { return { r.x, r.y, r.w, r.h }; }

    juce::String minus() { return juce::String::fromUTF8 ("\xE2\x88\x92"); }
    juce::String dot()   { return juce::String::fromUTF8 (" \xC2\xB7 "); }

    juce::String withThousands (long long v)
    {
        auto s = juce::String (v);
        for (int i = s.length() - 3; i > 0; i -= 3)
            s = s.substring (0, i) + "," + s.substring (i);
        return s;
    }

    juce::String kvText (double kv)  { return juce::String (kv, kv >= 100.0 ? 1 : 2) + " kV"; }
    juce::String degreesText (double c) { return withThousands (juce::roundToInt (c)) + juce::String::fromUTF8 (" \xC2\xB0" "C"); }

    //==========================================================================
    // Resources by their file names (robust to how BinaryData names its symbols)
    const char* resource (const char* fileName, int& size)
    {
        for (int i = 0; i < BinaryData::namedResourceListSize; ++i)
            if (std::strcmp (BinaryData::originalFilenames[i], fileName) == 0)
                return BinaryData::getNamedResource (BinaryData::namedResourceList[i], size);
        size = 0;
        return nullptr;
    }

    juce::Image loadImage (const char* fileName)
    {
        int size = 0;
        if (const char* data = resource (fileName, size))
            return juce::ImageFileFormat::loadFrom (data, (size_t) size);
        return {};
    }

    // The winding's own colour: F0 of each metal, linear, in menu order.
    constexpr float kWindingF0[s3::kNumMetals][3] = {
        { 0.600f, 0.600f, 0.620f },   // Superconductor (NbTi)
        { 0.972f, 0.960f, 0.915f },   // Silver
        { 0.955f, 0.638f, 0.538f },   // Copper
        { 1.000f, 0.782f, 0.344f },   // Gold
        { 0.800f, 0.790f, 0.760f },   // Rhodium
        { 0.730f, 0.730f, 0.710f },   // Iridium
        { 0.680f, 0.645f, 0.595f },   // Platinum-Iridium 10
        { 0.740f, 0.630f, 0.540f },   // Monel 400
        { 0.640f, 0.630f, 0.600f },   // Haynes 188
        { 0.630f, 0.615f, 0.585f },   // MP35N
        { 0.620f, 0.600f, 0.565f },   // Waspaloy
        { 0.620f, 0.595f, 0.555f },   // Inconel 718
        { 0.615f, 0.600f, 0.570f },   // Hastelloy C-276
        { 0.620f, 0.598f, 0.560f },   // Inconel 625
        { 0.615f, 0.590f, 0.550f } }; // René 41

    //==========================================================================
    // Transfer curves for composing in linear light
    struct Luts
    {
        static constexpr int kIndex = 16383;            // linear 0..1 in 14 bits
        std::array<float, 256> dec {};                  // sRGB code -> linear
        std::array<int, 256> dec14 {};                  // sRGB code -> linear index
        std::array<float, 256> cube {};                 // glow code -> (code / 255)^3
        std::array<juce::uint8, kIndex + 1> enc {};     // linear index -> sRGB code

        Luts()
        {
            for (int c = 0; c < 256; ++c)
            {
                const double s = c / 255.0;
                const double l = s <= 0.04045 ? s / 12.92 : std::pow ((s + 0.055) / 1.055, 2.4);
                dec[(size_t) c] = (float) l;
                dec14[(size_t) c] = (int) std::lround (l * kIndex);
                cube[(size_t) c] = (float) (s * s * s);
            }
            for (int i = 0; i <= kIndex; ++i)
            {
                const double l = i / (double) kIndex;
                const double s = l <= 0.0031308 ? l * 12.92 : 1.055 * std::pow (l, 1.0 / 2.4) - 0.055;
                enc[(size_t) i] = (juce::uint8) juce::jlimit (0, 255, (int) std::lround (s * 255.0));
            }
        }
    };

    const Luts& luts()
    {
        static const Luts l;
        return l;
    }

    // Decodes an image into packed RGB bytes.
    bool decodeRGB (const char* fileName, std::vector<juce::uint8>& out, int& w, int& h)
    {
        auto img = loadImage (fileName);
        if (! img.isValid())
            return false;
        w = img.getWidth();
        h = img.getHeight();
        out.assign ((size_t) w * (size_t) h * 3, 0);
        const juce::Image::BitmapData bd (img, juce::Image::BitmapData::readOnly);
        for (int y = 0; y < h; ++y)
        {
            const juce::uint8* line = bd.getLinePointer (y);
            juce::uint8* o = out.data() + (size_t) y * (size_t) w * 3;
            for (int x = 0; x < w; ++x, o += 3)
            {
                const juce::uint8* p = line + x * bd.pixelStride;
                if (bd.pixelFormat == juce::Image::RGB)
                {
                    const auto* px = reinterpret_cast<const juce::PixelRGB*> (p);
                    o[0] = px->getRed(); o[1] = px->getGreen(); o[2] = px->getBlue();
                }
                else if (bd.pixelFormat == juce::Image::ARGB)
                {
                    auto px = *reinterpret_cast<const juce::PixelARGB*> (p);
                    px.unpremultiply();
                    o[0] = px.getRed(); o[1] = px.getGreen(); o[2] = px.getBlue();
                }
                else
                {
                    o[0] = o[1] = o[2] = *p;
                }
            }
        }
        return true;
    }

    void shadowText (juce::Graphics& g, const juce::String& text, juce::Rectangle<float> r,
                     juce::Justification j, juce::Colour colour)
    {
        g.setColour (kShadow);
        g.drawText (text, r.translated (0.0f, 1.0f), j, false);
        g.setColour (colour);
        g.drawText (text, r, j, false);
    }

    // a small downward or upward chevron (the font has none)
    void chevron (juce::Graphics& g, float cx, float cy, float size, bool up, juce::Colour c)
    {
        juce::Path p;
        const float s = size * 0.5f;
        if (up) p.addTriangle (cx - s, cy + s * 0.55f, cx + s, cy + s * 0.55f, cx, cy - s * 0.55f);
        else    p.addTriangle (cx - s, cy - s * 0.55f, cx + s, cy - s * 0.55f, cx, cy + s * 0.55f);
        g.setColour (c);
        g.fillPath (p);
    }

    bool twoXFor (juce::Graphics& g)
    {
        return g.getInternalContext().getPhysicalPixelScaleFactor() > 1.01f;
    }
}

//==============================================================================
s3ui::FontSet::FontSet()
{
    const char* files[] = { "BarlowSemiCondensed-Regular.ttf", "BarlowSemiCondensed-Medium.ttf", "BarlowSemiCondensed-SemiBold.ttf" };
    for (size_t i = 0; i < faces.size(); ++i)
    {
        int size = 0;
        if (const char* data = resource (files[i], size))
            faces[i] = juce::Typeface::createSystemTypefaceFor (data, (size_t) size);
    }
}

juce::Font s3ui::font (float height, Weight weight, float tracking)
{
    juce::SharedResourcePointer<FontSet> set;
    const auto& face = set->faces[(size_t) weight];
    juce::FontOptions opts = face != nullptr ? juce::FontOptions (face) : juce::FontOptions();
    return juce::Font (opts.withHeight (height).withKerningFactor (tracking));
}

//==============================================================================
SuperalloyLookAndFeel::SuperalloyLookAndFeel()
{
    setColour (juce::ComboBox::textColourId,                   kText);
    setColour (juce::ComboBox::arrowColourId,                  kTextDim);
    setColour (juce::PopupMenu::backgroundColourId,            juce::Colour (0xf4121315));
    setColour (juce::PopupMenu::textColourId,                  juce::Colour (0xffe6e0d4));
    setColour (juce::PopupMenu::highlightedBackgroundColourId, juce::Colour (0xff5a3a1c));
    setColour (juce::PopupMenu::highlightedTextColourId,       juce::Colours::white);
    setColour (juce::Label::textColourId,                      kText);
    setColour (juce::TextEditor::backgroundColourId,           juce::Colour (0xff0b0c0e));
    setColour (juce::TextEditor::textColourId,                 kText);
    setColour (juce::TextEditor::highlightColourId,            juce::Colour (0xff7a4a1c));
    setColour (juce::TextEditor::outlineColourId,              juce::Colour (0x40ffffff));
    setColour (juce::TextEditor::focusedOutlineColourId,       kAmber.withAlpha (0.7f));
    setColour (juce::CaretComponent::caretColourId,            kAmber);
    setColour (juce::TooltipWindow::backgroundColourId,        juce::Colour (0xf0141518));
    setColour (juce::TooltipWindow::textColourId,              kText);
}

const juce::Image& SuperalloyLookAndFeel::faderCap (bool twoX)
{
    auto& img = caps[twoX ? 1 : 0];
    if (! img.isValid())
        img = loadImage (twoX ? "fader_cap_2x.png" : "fader_cap_1x.png");
    return img;
}

// The metal menu lives in its pocket in the faceplate: no box of its own,
// only the name, a hover light, and a chevron.
void SuperalloyLookAndFeel::drawComboBox (juce::Graphics& g, int width, int height, bool,
                                          int, int, int, int, juce::ComboBox& box)
{
    const auto r = juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height);
    if (box.isMouseOver (true) || box.isPopupActive())
    {
        g.setColour (juce::Colour (0x0effffff));
        g.fillRoundedRectangle (r.reduced (1.0f), 5.0f);
    }
    if (box.hasKeyboardFocus (true))
    {
        g.setColour (kAmber.withAlpha (0.45f));
        g.drawRoundedRectangle (r.reduced (1.0f), 5.0f, 1.0f);
    }
    chevron (g, (float) width - 18.0f, (float) height * 0.5f, 9.0f, box.isPopupActive(), kTextDim);
}

juce::Font SuperalloyLookAndFeel::getComboBoxFont (juce::ComboBox&)
{
    return s3ui::font (17.0f, s3ui::Weight::medium, 0.02f);
}

void SuperalloyLookAndFeel::positionComboBoxText (juce::ComboBox& box, juce::Label& label)
{
    label.setBounds (12, 0, box.getWidth() - 40, box.getHeight());
    label.setFont (getComboBoxFont (box));
    label.setJustificationType (juce::Justification::centredLeft);
}

juce::Font SuperalloyLookAndFeel::getPopupMenuFont()
{
    return s3ui::font (16.0f, s3ui::Weight::medium);
}

void SuperalloyLookAndFeel::drawPopupMenuBackground (juce::Graphics& g, int width, int height)
{
    g.fillAll (findColour (juce::PopupMenu::backgroundColourId));
    g.setColour (juce::Colour (0x30ffffff));
    g.drawRect (0, 0, width, height, 1);
}

juce::Font SuperalloyLookAndFeel::getLabelFont (juce::Label& label)
{
    return label.getFont();
}

int SuperalloyLookAndFeel::getSliderThumbRadius (juce::Slider& slider)
{
    const auto cap = slider.getProperties()["cap"].toString();
    if (cap == "drive")  return panel::kDriveThumbRadius;
    if (cap == "output") return panel::kOutputThumbRadius;
    return 7;
}

// Drive and Output: the rendered fader cap rides its slot (the slot, bed and
// scale are in the faceplate). The sidechain controls: a fine track and a knurled bead.
void SuperalloyLookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height,
                                              float sliderPos, float, float,
                                              juce::Slider::SliderStyle, juce::Slider& slider)
{
    const auto cap = slider.getProperties()["cap"].toString();
    const float cy = (float) y + (float) height * 0.5f;
    if (cap.isNotEmpty())
    {
        const bool drive = cap == "drive";
        const float w = (float) (drive ? panel::kDriveCapW : panel::kOutputCapW);
        const float h = (float) (drive ? panel::kDriveCapH : panel::kOutputCapH);
        const juce::Rectangle<float> r (sliderPos - w * 0.5f, cy - h * 0.5f, w, h);

        // contact shadow on the plate
        juce::DropShadow (juce::Colour (0xb0000000), drive ? 9 : 7, { 2, 5 }).drawForRectangle (g, r.reduced (3.0f, 4.0f).toNearestInt());
        const auto& img = faderCap (twoXFor (g));
        if (img.isValid())
        {
            g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
            g.drawImage (img, r, juce::RectanglePlacement::stretchToFit);
        }
        else
        {
            g.setColour (juce::Colour (0xffb9b6b0));
            g.fillRoundedRectangle (r, 3.0f);
        }
        if (slider.hasKeyboardFocus (false))
        {
            g.setColour (kAmber.withAlpha (0.6f));
            g.drawRoundedRectangle (r.expanded (2.5f), 5.0f, 1.0f);
        }
        return;
    }

    const bool fromZero = slider.getProperties().contains ("fromZero");
    const juce::Rectangle<float> track ((float) x, cy - 1.5f, (float) width, 3.0f);
    g.setColour (juce::Colour (0xff050506));
    g.fillRoundedRectangle (track.expanded (1.0f), 2.0f);
    g.setColour (juce::Colour (0x22ffffff));
    g.drawRoundedRectangle (track.expanded (1.5f), 2.5f, 0.8f);
    const float from = fromZero ? (float) slider.getPositionOfValue (0.0) : track.getX();
    g.setColour (kAmber.withAlpha (0.85f));
    g.fillRoundedRectangle (juce::Rectangle<float>::leftTopRightBottom (juce::jmin (from, sliderPos), track.getY(),
                                                                         juce::jmax (from, sliderPos), track.getBottom()), 1.5f);
    const juce::Rectangle<float> bead (sliderPos - 6.0f, cy - 6.0f, 12.0f, 12.0f);
    g.setColour (juce::Colour (0x90000000));
    g.fillEllipse (bead.translated (0.5f, 1.5f));
    juce::ColourGradient metal (juce::Colour (0xffeceae4), bead.getX(), bead.getY(),
                                juce::Colour (0xff6c6a66), bead.getRight(), bead.getBottom(), false);
    g.setGradientFill (metal);
    g.fillEllipse (bead);
    g.setColour (juce::Colour (0x80201c18));
    g.drawEllipse (bead.reduced (0.5f), 0.8f);
    if (slider.hasKeyboardFocus (false))
    {
        g.setColour (kAmber.withAlpha (0.6f));
        g.drawEllipse (bead.expanded (2.5f), 1.0f);
    }
}

//==============================================================================
SegmentSwitch::SegmentSwitch (juce::RangedAudioParameter& param, juce::StringArray segmentLabels,
                              const juce::String& title, const juce::String& description)
    : attachment (param, [this] (float v) { current = juce::jlimit (0, labels.size() - 1, (int) std::lround (v)); repaint(); }),
      labels (std::move (segmentLabels))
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
    const auto inner = getLocalBounds().toFloat().reduced (2.5f);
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
    g.setColour (juce::Colour (0xff070708));
    g.fillRoundedRectangle (r, 5.0f);
    g.setColour (juce::Colour (0x26ffffff));
    g.drawRoundedRectangle (r, 5.0f, 0.8f);

    const auto seg = segmentBounds (current);
    juce::ColourGradient key (juce::Colour (0xff3c342a), seg.getX(), seg.getY(),
                              juce::Colour (0xff1d1915), seg.getX(), seg.getBottom(), false);
    g.setGradientFill (key);
    g.fillRoundedRectangle (seg, 4.0f);
    g.setColour (kAmber.withAlpha (0.55f));
    g.drawRoundedRectangle (seg.reduced (0.5f), 4.0f, 0.8f);

    if (hasKeyboardFocus (false))
    {
        g.setColour (kAmber.withAlpha (0.6f));
        g.drawRoundedRectangle (r.expanded (1.5f), 6.5f, 1.0f);
    }

    g.setFont (s3ui::font (12.5f, s3ui::Weight::semibold, 0.1f));
    for (int i = 0; i < labels.size(); ++i)
    {
        g.setColour (i == current ? kAmber : kTextDim);
        g.drawText (labels[i], segmentBounds (i), juce::Justification::centred, false);
    }
}

//==============================================================================
LedToggle::LedToggle (const juce::String& caption, const juce::String& subCaption, juce::Colour ledColour)
    : juce::Button (caption), sub (subCaption), led (ledColour)
{
    setClickingTogglesState (true);
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
    setWantsKeyboardFocus (true);
}

// A key with a lamp: a raised face when off, pressed in and lit when on.
void LedToggle::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    const bool on = getToggleState();
    const auto r = getLocalBounds().toFloat().reduced (0.5f);

    juce::ColourGradient face (on || down ? juce::Colour (0xff1a1b1e) : juce::Colour (0xff2c2e33), r.getX(), r.getY(),
                               on || down ? juce::Colour (0xff111214) : juce::Colour (0xff17181b), r.getX(), r.getBottom(), false);
    g.setGradientFill (face);
    g.fillRoundedRectangle (r, 5.0f);
    if (! (on || down))
    {
        g.setColour (juce::Colour (0x24ffffff));                 // top edge of a raised key
        g.drawLine (r.getX() + 5.0f, r.getY() + 0.8f, r.getRight() - 5.0f, r.getY() + 0.8f, 0.8f);
    }
    if (highlighted)
    {
        g.setColour (juce::Colour (0x0cffffff));
        g.fillRoundedRectangle (r, 5.0f);
    }
    g.setColour (juce::Colour (0xa0000000));
    g.drawRoundedRectangle (r, 5.0f, 1.0f);
    if (hasKeyboardFocus (false))
    {
        g.setColour (kAmber.withAlpha (0.6f));
        g.drawRoundedRectangle (r.expanded (1.5f), 6.5f, 1.0f);
    }

    // the lamp
    const juce::Point<float> c (r.getX() + 15.0f, r.getCentreY());
    if (on)
    {
        juce::ColourGradient halo (led.withAlpha (0.55f), c.x, c.y, led.withAlpha (0.0f), c.x + 13.0f, c.y, true);
        g.setGradientFill (halo);
        g.fillEllipse (c.x - 13.0f, c.y - 13.0f, 26.0f, 26.0f);
        juce::ColourGradient lit (juce::Colours::white.interpolatedWith (led, 0.35f), c.x - 1.0f, c.y - 1.5f, led, c.x + 3.0f, c.y + 3.0f, true);
        g.setGradientFill (lit);
    }
    else
    {
        g.setColour (led.withMultipliedBrightness (0.22f).withMultipliedSaturation (0.7f));
    }
    g.fillEllipse (c.x - 4.0f, c.y - 4.0f, 8.0f, 8.0f);
    g.setColour (juce::Colour (0x90000000));
    g.drawEllipse (c.x - 4.5f, c.y - 4.5f, 9.0f, 9.0f, 1.0f);

    const auto label = r.withTrimmedLeft (28.0f).withTrimmedRight (8.0f);
    g.setFont (s3ui::font (15.0f, s3ui::Weight::semibold, 0.14f));
    g.setColour (on ? kText : kTextDim);
    const float capW = juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), getButtonText());
    g.drawText (getButtonText(), label, juce::Justification::centredLeft, false);
    if (sub.isNotEmpty())
    {
        g.setFont (s3ui::font (11.0f, s3ui::Weight::medium, 0.1f));
        g.setColour (on ? led.interpolatedWith (kText, 0.35f) : kTextFaint);
        g.drawText (sub, label.withTrimmedLeft (capW + 9.0f), juce::Justification::centredLeft, true);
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

void FoldButton::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    const bool open = getToggleState();
    const auto r = getLocalBounds().toFloat().reduced (0.5f);
    const float radius = r.getHeight() * 0.5f;
    juce::ColourGradient face (open || down ? juce::Colour (0xff1a1b1e) : juce::Colour (0xff2c2e33), r.getX(), r.getY(),
                               open || down ? juce::Colour (0xff111214) : juce::Colour (0xff17181b), r.getX(), r.getBottom(), false);
    g.setGradientFill (face);
    g.fillRoundedRectangle (r, radius);
    if (highlighted)
    {
        g.setColour (juce::Colour (0x0cffffff));
        g.fillRoundedRectangle (r, radius);
    }
    g.setColour (open ? kAmber.withAlpha (0.5f) : juce::Colour (0xa0000000));
    g.drawRoundedRectangle (r, radius, 1.0f);
    if (hasKeyboardFocus (false))
    {
        g.setColour (kAmber.withAlpha (0.6f));
        g.drawRoundedRectangle (r.expanded (1.5f), radius + 1.5f, 1.0f);
    }
    g.setFont (s3ui::font (13.5f, s3ui::Weight::semibold, 0.14f));
    const float tw = juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), caption);
    const float x0 = r.getCentreX() - (tw + 16.0f) * 0.5f;
    g.setColour (open ? kAmber : kText);
    g.drawText (caption, juce::Rectangle<float> (x0, r.getY(), tw + 2.0f, r.getHeight()), juce::Justification::centredLeft, false);
    chevron (g, x0 + tw + 11.0f, r.getCentreY(), 8.0f, open, open ? kAmber : kTextDim);
}

//==============================================================================
// HeroView: the render, its winding colour per metal, and its glow per frame.
struct HeroView::Level
{
    bool tried = false, ok = false;
    int w = 0, h = 0;
    juce::Rectangle<int> box;                                // where the glow can be seen (level px)
    std::vector<juce::uint8> base, wind, glow, rest;         // packed RGB; glow and rest cover `box`
    juce::Image frame;
    int metal = -1, tempKey = INT_MIN;
};

namespace
{
    // the glow changes visibly in steps of about a degree; compose in half-degree steps
    int tempKeyFor (int metal, double tempC)
    {
        if (s3::isSuperconductor (metal) || s3::glow::at (tempC).brightness <= 0.0f)
            return -1;
        return (int) std::lround (tempC * 2.0);
    }
}

HeroView::HeroView()
{
    setOpaque (true);
    setInterceptsMouseClicks (false, false);
    setTitle ("Transformer chain");
}

HeroView::~HeroView() = default;

HeroView::Level& HeroView::level (bool twoX)
{
    auto& L = levels[twoX ? 1 : 0];
    if (L == nullptr)
        L = std::make_unique<Level>();
    if (! L->tried)
    {
        L->tried = true;
        int w = 0, h = 0, gw = 0, gh = 0, ww = 0, wh = 0;
        const bool baseOk = decodeRGB (twoX ? "hero_base_2x.jpg" : "hero_base_1x.jpg", L->base, w, h);
        const bool windOk = decodeRGB (twoX ? "hero_wind_2x.jpg" : "hero_wind_1x.jpg", L->wind, ww, wh);
        const bool glowOk = decodeRGB (twoX ? "hero_glow_2x.png" : "hero_glow_1x.png", L->glow, gw, gh);
        const auto b = twoX ? s3::hero::kGlowBox2x : s3::hero::kGlowBox1x;
        L->box = { b.x, b.y, b.w, b.h };
        L->ok = baseOk && windOk && glowOk && ww == w && wh == h && gw == b.w && gh == b.h
                && juce::Rectangle<int> (w, h).contains (L->box);
        if (L->ok)
        {
            L->w = w;
            L->h = h;
            L->rest.assign ((size_t) b.w * (size_t) b.h * 3, 0);
            L->frame = juce::Image (juce::Image::ARGB, w, h, false);
        }
    }
    return *L;
}

// The render with this metal's windings: dec(base) + F0 * dec(wind), in linear light.
void HeroView::prepareMetal (Level& L, int m)
{
    const auto& lut = luts();
    const float* f0 = kWindingF0[juce::jlimit (0, s3::kNumMetals - 1, m)];
    juce::Image::BitmapData bd (L.frame, juce::Image::BitmapData::writeOnly);
    for (int y = 0; y < L.h; ++y)
    {
        juce::uint8* line = bd.getLinePointer (y);
        const juce::uint8* b = L.base.data() + (size_t) y * (size_t) L.w * 3;
        const juce::uint8* wv = L.wind.data() + (size_t) y * (size_t) L.w * 3;
        const bool rowInBox = y >= L.box.getY() && y < L.box.getBottom();
        juce::uint8* rest = rowInBox ? L.rest.data() + (size_t) (y - L.box.getY()) * (size_t) L.box.getWidth() * 3 : nullptr;
        for (int x = 0; x < L.w; ++x, b += 3, wv += 3)
        {
            juce::uint8 c[3];
            for (int ch = 0; ch < 3; ++ch)
            {
                const float v = lut.dec[b[ch]] + f0[ch] * lut.dec[wv[ch]];
                c[ch] = lut.enc[(size_t) juce::jmin (Luts::kIndex, (int) (v * (float) Luts::kIndex + 0.5f))];
            }
            reinterpret_cast<juce::PixelARGB*> (line + x * bd.pixelStride)->setARGB (255, c[0], c[1], c[2]);
            if (rest != nullptr && x >= L.box.getX() && x < L.box.getRight())
            {
                juce::uint8* o = rest + (size_t) (x - L.box.getX()) * 3;
                o[0] = c[0]; o[1] = c[1]; o[2] = c[2];
            }
        }
    }
    L.metal = m;
    L.tempKey = -1;                                          // the frame now holds the rest state
}

// The glow: out = enc(dec(rest) + kGain * brightness(T) * colour(T) * kGlowMax * (code / 255)^3)
void HeroView::compose (Level& L, double t)
{
    const auto& lut = luts();
    const auto e = s3::glow::at (t);
    const float s = kGain * e.brightness * s3::hero::kGlowMax * (float) Luts::kIndex;
    const float k[3] = { s * e.r, s * e.g, s * e.b };
    std::array<std::array<int, 256>, 3> add {};
    for (int ch = 0; ch < 3; ++ch)
        for (int c = 0; c < 256; ++c)
            add[(size_t) ch][(size_t) c] = juce::jmin (Luts::kIndex, (int) (k[ch] * lut.cube[(size_t) c] + 0.5f));

    const auto& b = L.box;
    juce::Image::BitmapData bd (L.frame, b.getX(), b.getY(), b.getWidth(), b.getHeight(), juce::Image::BitmapData::writeOnly);
    for (int y = 0; y < b.getHeight(); ++y)
    {
        juce::uint8* line = bd.getLinePointer (y);
        const juce::uint8* r = L.rest.data() + (size_t) y * (size_t) b.getWidth() * 3;
        const juce::uint8* g = L.glow.data() + (size_t) y * (size_t) b.getWidth() * 3;
        for (int x = 0; x < b.getWidth(); ++x, r += 3, g += 3)
        {
            const int R = juce::jmin (Luts::kIndex, lut.dec14[r[0]] + add[0][g[0]]);
            const int G = juce::jmin (Luts::kIndex, lut.dec14[r[1]] + add[1][g[1]]);
            const int B = juce::jmin (Luts::kIndex, lut.dec14[r[2]] + add[2][g[2]]);
            reinterpret_cast<juce::PixelARGB*> (line + x * bd.pixelStride)->setARGB (255, lut.enc[(size_t) R], lut.enc[(size_t) G], lut.enc[(size_t) B]);
        }
    }
}

const juce::Image& HeroView::composeForTest (bool twoX, int m, double t)
{
    auto& L = level (twoX);
    if (L.ok)
    {
        if (L.metal != m)
            prepareMetal (L, m);
        compose (L, s3::isSuperconductor (m) ? 25.0 : t);
        L.tempKey = INT_MIN;                                 // the next paint composes again
    }
    return L.frame;
}

void HeroView::setState (int m, double t, double d)
{
    if (s3::isSuperconductor (m))
        t = 25.0;
    const bool glowChanged = m != metal || tempKeyFor (m, t) != tempKeyFor (metal, tempC);
    const bool textChanged = juce::roundToInt (t) != juce::roundToInt (tempC) || std::abs (d - driveDb) > 0.004
                             || std::abs (s3::gate::kilovolts (m, t) - s3::gate::kilovolts (metal, tempC)) > 0.004;
    metal = m;
    tempC = t;
    driveDb = d;
    if (glowChanged || textChanged)
        repaint();
}

void HeroView::paint (juce::Graphics& g)
{
    auto& L = level (twoXFor (g));
    if (L.ok)
    {
        if (L.metal != metal)
            prepareMetal (L, metal);
        const int key = tempKeyFor (metal, tempC);
        if (key != L.tempKey)
        {
            compose (L, key < 0 ? 25.0 : tempC);
            L.tempKey = key;
        }
        g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
        g.drawImage (L.frame, getLocalBounds().toFloat());
    }
    else
    {
        g.fillAll (juce::Colours::black);
    }
    drawCallouts (g);
}

void HeroView::drawCallouts (juce::Graphics& g)
{
    using s3ui::Weight;
    const bool sc = s3::isSuperconductor (metal);
    const auto ratio = withThousands (std::llround (s3::drive::stepUpRatio (driveDb)));

    auto block = [&] (float cx, float y, const juce::String& caption, const juce::String& value,
                      const juce::String& sub, juce::Colour valueColour)
    {
        const juce::Rectangle<float> col (cx - 110.0f, y, 220.0f, 14.0f);
        g.setFont (s3ui::font (12.0f, Weight::semibold, 0.2f));
        shadowText (g, caption, col, juce::Justification::centred, kTextDim);
        g.setFont (s3ui::font (25.0f, Weight::semibold, 0.03f));
        shadowText (g, value, col.withY (y + 15.0f).withHeight (26.0f), juce::Justification::centred, valueColour);
        if (sub.isNotEmpty())
        {
            g.setFont (s3ui::font (13.0f, Weight::medium, 0.12f));
            shadowText (g, sub, col.withY (y + 42.0f).withHeight (15.0f), juce::Justification::centred, kAmber.withAlpha (0.9f));
        }
    };

    block (172.0f, 46.0f, "T1" + dot() + "STEP-UP", "1 : " + ratio, "BUS " + kvText (s3::drive::kilovoltsAt0dBFS (driveDb)), kText);
    block (828.0f, 46.0f, "T2" + dot() + "STEP-DOWN", ratio + " : 1", "LINE " + juce::String (s3::drive::kLineVoltsAt0dBFS, 2) + " V", kText);

    const double kv = s3::gate::kilovolts (metal, tempC);
    block (500.0f, 6.0f, "GATED METAL", sc ? juce::String ("NOT GATED") : "GATE " + (kv < 0.0 ? minus() : juce::String ("+")) + kvText (std::abs (kv)),
           {}, kText);

    const auto hot = tempC >= 480.0 && ! sc;
    block (500.0f, 304.0f, sc ? "WINDING" + dot() + "NbTi" + dot() + juce::String::fromUTF8 ("0 \xCE\xA9") : juce::String ("WINDING"),
           degreesText (tempC), {}, hot ? Superalloy3AudioProcessorEditor::glowColour (juce::jmax (950.0, tempC)).withAlpha (1.0f) : kText);
}

//==============================================================================
SidechainPanel::SidechainPanel (Superalloy3AudioProcessor& p)
    : proc (p),
      key     (*p.apvts.getParameter ("key"),      { "INTERNAL", "EXTERNAL" }, "Key", "Key source: Internal (the main input) or External (the sidechain input)"),
      listen  (*p.apvts.getParameter ("listen"),   { "OFF", "ON" }, "SC Listen", "SC Listen: hear the filtered key in place of the output"),
      hpSlope (*p.apvts.getParameter ("hp_slope"), { "OFF", "12", "18", "24" }, "SC high-pass slope", "Sidechain high-pass: off, or 12, 18 or 24 dB per octave"),
      lpSlope (*p.apvts.getParameter ("lp_slope"), { "OFF", "12", "18", "24" }, "SC low-pass slope", "Sidechain low-pass: off, or 12, 18 or 24 dB per octave")
{
    for (auto* c : { &key, &listen, &hpSlope, &lpSlope })
        addAndMakeVisible (*c);

    auto setup = [this] (juce::Slider& s, const juce::String& title)
    {
        s.setSliderStyle (juce::Slider::LinearHorizontal);
        s.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        s.setTitle (title);
        s.setVelocityModeParameters (0.25, 1, 0.0, true, juce::ModifierKeys::shiftModifier);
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
        repaint (getLocalBounds().removeFromTop (26));
    }
}

void SidechainPanel::resized()
{
    key.setBounds (90, 30, 220, 24);
    listen.setBounds (392, 30, 132, 24);
    hpSlope.setBounds (90, 60, 220, 24);
    hpFreq.setBounds (322, 60, 140, 24);
    lpSlope.setBounds (90, 90, 220, 24);
    lpFreq.setBounds (322, 90, 140, 24);
    bellFreq.setBounds (90, 120, 100, 24);
    bellGain.setBounds (250, 120, 100, 24);
    bellQ.setBounds (410, 120, 70, 24);
}

void SidechainPanel::paint (juce::Graphics& g)
{
    using s3ui::Weight;
    const auto r = getLocalBounds().toFloat().reduced (0.5f);
    juce::DropShadow (juce::Colour (0xc0000000), 18, { 0, 6 }).drawForRectangle (g, getLocalBounds().reduced (6));
    g.setColour (kGlass);
    g.fillRoundedRectangle (r, 8.0f);
    g.setColour (juce::Colour (0x38ffffff));
    g.drawRoundedRectangle (r, 8.0f, 1.0f);

    g.setFont (s3ui::font (13.0f, Weight::semibold, 0.22f));
    g.setColour (kText);
    g.drawText ("SIDECHAIN", 16, 6, 200, 18, juce::Justification::centredLeft);
    g.setFont (s3ui::font (13.0f, Weight::medium, 0.06f));
    g.drawText ("GR " + juce::String (gr, 2) + " dB", getWidth() - 216, 6, 200, 18, juce::Justification::centredRight);
    if (keyExternal && ! keyIn)
    {
        g.setColour (kAmber);
        g.drawText ("NO SIDECHAIN INPUT", 160, 6, 220, 18, juce::Justification::centred);
    }

    g.setFont (s3ui::font (12.0f, Weight::semibold, 0.16f));
    g.setColour (kTextDim);
    g.drawText ("KEY",       16, 30, 70, 24, juce::Justification::centredLeft);
    g.drawText ("LISTEN",   326, 30, 62, 24, juce::Justification::centredLeft);
    g.drawText ("HIGH-PASS", 16, 60, 74, 24, juce::Justification::centredLeft);
    g.drawText ("LOW-PASS",  16, 90, 74, 24, juce::Justification::centredLeft);
    g.drawText ("BELL",      16, 120, 70, 24, juce::Justification::centredLeft);

    auto value = [&] (const char* id) { return proc.apvts.getParameter (id)->getCurrentValueAsText(); };
    g.setFont (s3ui::font (13.0f, Weight::medium, 0.03f));
    g.setColour (kText);
    g.drawText (value ("hp_freq"),   468, 60, 66, 24, juce::Justification::centredLeft);
    g.drawText (value ("lp_freq"),   468, 90, 66, 24, juce::Justification::centredLeft);
    g.drawText (value ("bell_freq"), 194, 120, 54, 24, juce::Justification::centredLeft);
    g.drawText (value ("bell_gain"), 354, 120, 56, 24, juce::Justification::centredLeft);
    g.drawText ("Q " + value ("bell_q"), 484, 120, 52, 24, juce::Justification::centredLeft);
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

//==============================================================================
namespace
{
    // The value in a display window: click to type a value.
    struct ValueReadout final : public juce::Label
    {
        ValueReadout (juce::Slider& s, juce::RangedAudioParameter& p, const juce::String& title) : slider (s), param (p)
        {
            setTitle (title);
            setTooltip ("Click to type a value");
            setEditable (true, true, false);
            setJustificationType (juce::Justification::centred);
            setFont (s3ui::font (16.0f, s3ui::Weight::semibold, 0.04f));
            setColour (juce::Label::textColourId, kText);
            setColour (juce::Label::textWhenEditingColourId, kText);
            setColour (juce::Label::backgroundWhenEditingColourId, juce::Colour (0xff0b0c0e));
            setColour (juce::Label::outlineWhenEditingColourId, kAmber.withAlpha (0.6f));
            setMouseCursor (juce::MouseCursor::IBeamCursor);
            refresh();
            onTextChange = [this]
            {
                auto t = getText().replace (juce::String::fromUTF8 ("\xE2\x88\x92"), "-").retainCharacters ("0123456789.-+");
                if (t.containsAnyOf ("0123456789"))
                    slider.setValue (juce::jlimit (slider.getMinimum(), slider.getMaximum(), t.getDoubleValue()), juce::sendNotificationSync);
                refresh();
            };
        }
        void refresh() { setText (param.getCurrentValueAsText(), juce::dontSendNotification); }
        void editorShown (juce::TextEditor* ed) override
        {
            ed->setJustification (juce::Justification::centred);
            ed->setText (juce::String (slider.getValue(), 2), false);
            ed->selectAll();
        }
        juce::Slider& slider;
        juce::RangedAudioParameter& param;
    };
}

EditorCanvas::EditorCanvas (Superalloy3AudioProcessor& p)
    : processorRef (p),
      eqButton ("EQ", "S2" + dot() + "BELOW", kAmber),
      bypassButton ("BYPASS", {}, kRed),
      sidechain (p)
{
    setLookAndFeel (&lnf);
    setOpaque (true);
    metalParam = p.apvts.getRawParameterValue ("metal");
    keyParam = p.apvts.getRawParameterValue ("key");
    driveParam = p.apvts.getRawParameterValue ("drive");

    addAndMakeVisible (hero);

    metalBox.addItemList (Superalloy3AudioProcessor::metalNames(), 1);
    metalBox.setTitle ("Metal");
    metalBox.setTooltip ("Metal: the winding, its magnetisation, its resistance and its heat");
    addAndMakeVisible (metalBox);
    metalAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (processorRef.apvts, "metal", metalBox);
    metalBox.onChange = [this] { hero.setState (juce::jlimit (0, s3::kNumMetals - 1, metalBox.getSelectedItemIndex()), tempShown, driveParam->load()); };

    eqButton.setTitle ("EQ");
    eqButton.setTooltip ("EQ: Superalloy 2 at Gate Below, in full (its curve and its harmonics), before the compressor");
    bypassButton.setTitle ("Bypass");
    bypassButton.setTooltip ("True bypass: the input, delayed to match, untouched");
    addAndMakeVisible (eqButton);
    addAndMakeVisible (bypassButton);
    eqAttachment = std::make_unique<ButtonAttachment> (processorRef.apvts, "eq", eqButton);
    bypassAttachment = std::make_unique<ButtonAttachment> (processorRef.apvts, "bypass", bypassButton);

    for (auto* s : { static_cast<juce::Slider*> (&driveSlider), static_cast<juce::Slider*> (&outputSlider) })
    {
        s->setSliderStyle (juce::Slider::LinearHorizontal);
        s->setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        s->setVelocityModeParameters (0.2, 1, 0.0, true, juce::ModifierKeys::shiftModifier);   // Shift-drag: fine
        addAndMakeVisible (*s);
    }
    driveSlider.getProperties().set ("cap", "drive");
    outputSlider.getProperties().set ("cap", "output");
    driveSlider.setTitle ("Drive");
    driveSlider.setTooltip ("Drive: the step-up ratio. ONSET = first touch on a steady 0 dBFS sine. Shift-drag for fine; double-click for ONSET");
    outputSlider.setTitle ("Output");
    outputSlider.setTooltip ("Output: level after the step-down. Shift-drag for fine; double-click for 0 dB");
    driveAttachment = std::make_unique<SliderAttachment> (processorRef.apvts, "drive", driveSlider);
    outputAttachment = std::make_unique<SliderAttachment> (processorRef.apvts, "output", outputSlider);
    driveSlider.setDoubleClickReturnValue (true, 0.0);
    outputSlider.setDoubleClickReturnValue (true, 0.0);

    auto* dr = new ValueReadout (driveSlider, *p.apvts.getParameter ("drive"), "Drive value");
    auto* orr = new ValueReadout (outputSlider, *p.apvts.getParameter ("output"), "Output value");
    driveReadout.reset (dr);
    outputReadout.reset (orr);
    addAndMakeVisible (*dr);
    addAndMakeVisible (*orr);
    driveSlider.onValueChange = [this, dr]
    {
        dr->refresh();
        hero.setState (juce::jlimit (0, s3::kNumMetals - 1, (int) std::lround (metalParam->load())), tempShown, driveSlider.getValue());
    };
    outputSlider.onValueChange = [orr] { orr->refresh(); };

    addAndMakeVisible (fold);
    fold.onClick = [this] { sidechain.setVisible (fold.getToggleState()); updateFoldCaption(); };
    addChildComponent (sidechain);
    updateFoldCaption();

    hero.setState (juce::jlimit (0, s3::kNumMetals - 1, (int) std::lround (metalParam->load())), 25.0, driveParam->load());
}

EditorCanvas::~EditorCanvas()
{
    metalAttachment.reset();
    eqAttachment.reset();
    bypassAttachment.reset();
    driveAttachment.reset();
    outputAttachment.reset();
    setLookAndFeel (nullptr);
}

const juce::Image& EditorCanvas::plate (bool twoX)
{
    auto& img = plates[twoX ? 1 : 0];
    if (! img.isValid())
        img = loadImage (twoX ? "plate_2x.jpg" : "plate_1x.jpg");
    return img;
}

void EditorCanvas::resized()
{
    hero.setBounds (0, panel::kHeroY0, panel::kWidth, panel::kHeroY1 - panel::kHeroY0);
    metalBox.setBounds (toRect (panel::kMetalPocket).reduced (3));
    eqButton.setBounds (toRect (panel::kEqPocket).reduced (3));
    bypassButton.setBounds (toRect (panel::kBypassPocket).reduced (3));
    driveSlider.setBounds (toRect (panel::kDriveSlider));
    outputSlider.setBounds (toRect (panel::kOutputSlider));
    fold.setBounds (toRect (panel::kScPocket).reduced (3));
    driveReadout->setBounds (toRect (panel::kDrivePill).reduced (2));
    outputReadout->setBounds (toRect (panel::kOutputPill).reduced (2));
    sidechain.setBounds (446, 266, 540, 148);
}

void EditorCanvas::updateFoldCaption()
{
    const bool external = keyParam->load() >= 0.5f;
    if (fold.getToggleState())
        fold.caption = "CLOSE";
    else
        fold.caption = external ? (keyPresent ? "KEY EXTERNAL" : "KEY EXT" + dot() + "NO INPUT") : "KEY INTERNAL";
    fold.repaint();
}

void EditorCanvas::setMetersForSnapshot (float grDb, float tempC, bool openSidechain)
{
    snapshotMode = true;
    grShown = grHold = grDb;
    tempShown = tempC;
    fold.setToggleState (openSidechain, juce::dontSendNotification);
    sidechain.setVisible (openSidechain);
    sidechain.setMeter (grDb, keyPresent, keyParam->load() >= 0.5f);
    updateFoldCaption();
    hero.setState (juce::jlimit (0, s3::kNumMetals - 1, (int) std::lround (metalParam->load())), tempC, driveParam->load());
    repaint();
}

void EditorCanvas::tick()
{
    if (snapshotMode)
        return;
    const float gr = processorRef.takeGainReductionPeak();
    const float t = processorRef.windingTemperature();
    const bool kp = processorRef.externalKeyPresent();

    float hold = grHold;
    if (gr >= hold)          { hold = gr; holdTicks = 45; }        // 1.5 s at 30 Hz
    else if (holdTicks > 0)  { --holdTicks; }
    else                     { hold = juce::jmax (gr, hold - 0.25f); }

    const bool changed = std::abs (gr - grShown) > 0.004f || std::abs (hold - grHold) > 0.004f
                         || (t >= s3::temp::kDraperC) != (tempShown >= s3::temp::kDraperC);
    grShown = gr;
    grHold = hold;
    tempShown = t;
    if (kp != keyPresent) { keyPresent = kp; updateFoldCaption(); }
    sidechain.setMeter (gr, keyPresent, keyParam->load() >= 0.5f);
    hero.setState (juce::jlimit (0, s3::kNumMetals - 1, (int) std::lround (metalParam->load())), t, driveParam->load());
    if (changed)
        repaint (toRect (panel::kGrWindow));
}

void EditorCanvas::paint (juce::Graphics& g)
{
    using s3ui::Weight;
    const auto& img = plate (twoXFor (g));
    if (img.isValid())
    {
        g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
        g.drawImage (img, getLocalBounds().toFloat());
    }
    else
    {
        g.fillAll (juce::Colour (0xff17181b));
    }

    paintGainReduction (g);

    // footer
    g.setFont (s3ui::font (11.5f, Weight::semibold, 0.24f));
    g.setColour (kTextFaint);
    g.drawText ("wavRely MASTERING SYSTEMS", 26, panel::kFooterY, 300, 18, juce::Justification::centredLeft);
    const int os = processorRef.oversamplingFactor();
    g.drawText (juce::String::fromUTF8 ("46.4 ms") + (os > 1 ? dot() + juce::String (os) + juce::String::fromUTF8 ("\xC3\x97 OS") : juce::String())
                    + dot() + "v" + SUPERALLOY3_VERSION,
                panel::kWidth - 326, panel::kFooterY, 300, 18, juce::Justification::centredRight);
}

// The gain-reduction window: the number, 24 one-dB lamps with a peak hold, the zone.
void EditorCanvas::paintGainReduction (juce::Graphics& g)
{
    using s3ui::Weight;
    const auto w = toRect (panel::kGrWindow).toFloat();
    const int metal = juce::jlimit (0, s3::kNumMetals - 1, (int) std::lround (metalParam->load()));
    const bool superconductor = s3::isSuperconductor (metal);
    const float x0 = w.getX() + 14.0f, x1 = w.getRight() - 14.0f;

    g.setFont (s3ui::font (12.0f, Weight::semibold, 0.2f));
    g.setColour (kTextDim);
    g.drawText ("GAIN REDUCTION", juce::Rectangle<float> (x0, w.getY() + 9.0f, 160.0f, 14.0f), juce::Justification::centredLeft, false);

    juce::String zone; juce::Colour zoneColour;
    if (superconductor)                        { zone = "NULL";  zoneColour = kTextDim; }
    else if (tempShown >= s3::temp::kDraperC)  { zone = "GLOW";  zoneColour = kOrange; }
    else if (grShown >= 0.1f)                  { zone = "VERGE"; zoneColour = kAmber; }
    else                                       { zone = "GREEN"; zoneColour = kGreen; }
    g.setColour (zoneColour);
    g.drawText (zone, juce::Rectangle<float> (x1 - 100.0f, w.getY() + 9.0f, 100.0f, 14.0f), juce::Justification::centredRight, false);

    // the number
    g.setFont (s3ui::font (44.0f, Weight::semibold, 0.0f));
    const auto num = juce::String (grShown, 2);
    const float nw = juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), num);
    g.setColour (kText);
    g.drawText (num, juce::Rectangle<float> (x0 - 1.0f, w.getY() + 25.0f, nw + 4.0f, 44.0f), juce::Justification::centredLeft, false);
    g.setFont (s3ui::font (16.0f, Weight::medium, 0.04f));
    g.setColour (kTextDim);
    g.drawText ("dB", juce::Rectangle<float> (x0 + nw + 6.0f, w.getY() + 42.0f, 30.0f, 20.0f), juce::Justification::centredLeft, false);
    g.setFont (s3ui::font (12.0f, Weight::medium, 0.08f));
    g.drawText ("HOLD " + juce::String (grHold, 2), juce::Rectangle<float> (x1 - 90.0f, w.getY() + 46.0f, 90.0f, 16.0f), juce::Justification::centredRight, false);

    // 24 lamps, one per dB
    const float top = w.getY() + 78.0f, h = 13.0f, gap = 2.0f;
    const float segW = (x1 - x0 - gap * 23.0f) / 24.0f;
    const int lit = juce::jlimit (0, 24, (int) std::floor (grShown + 0.5f));
    const int holdSeg = juce::jlimit (0, 24, (int) std::floor (grHold + 0.5f));
    auto lampColour = [] (int i) { return i < 6 ? kAmber : (i < 12 ? kOrange : kRed); };
    for (int i = 0; i < 24; ++i)
    {
        const juce::Rectangle<float> seg (x0 + (float) i * (segW + gap), top, segW, h);
        const bool on = i < lit || (i == holdSeg - 1 && holdSeg > lit);
        const auto c = lampColour (i);
        if (on)
        {
            g.setColour (c.withAlpha (0.22f));
            g.fillRoundedRectangle (seg.expanded (2.5f), 3.0f);
            juce::ColourGradient lamp (c.brighter (0.35f), seg.getCentreX(), seg.getY(), c, seg.getCentreX(), seg.getBottom(), false);
            g.setGradientFill (lamp);
        }
        else
        {
            g.setColour (c.withMultipliedBrightness (0.16f).withMultipliedSaturation (0.75f));
        }
        g.fillRoundedRectangle (seg, 1.5f);
    }
    g.setFont (s3ui::font (11.0f, Weight::medium, 0.05f));
    g.setColour (kTextFaint);
    for (int db : { 0, 6, 12, 18, 24 })
    {
        const float x = db == 0 ? x0 : (db == 24 ? x1 : x0 + (float) db * (segW + gap) - gap * 0.5f);
        const auto j = db == 0 ? juce::Justification::centredLeft : (db == 24 ? juce::Justification::centredRight : juce::Justification::centred);
        const juce::Rectangle<float> r = db == 0 ? juce::Rectangle<float> (x, top + h + 3.0f, 24.0f, 13.0f)
                                       : (db == 24 ? juce::Rectangle<float> (x - 24.0f, top + h + 3.0f, 24.0f, 13.0f)
                                                   : juce::Rectangle<float> (x - 12.0f, top + h + 3.0f, 24.0f, 13.0f));
        g.drawText (juce::String (db), r, j, false);
    }
}

//==============================================================================
Superalloy3AudioProcessorEditor::Superalloy3AudioProcessorEditor (Superalloy3AudioProcessor& p)
    : AudioProcessorEditor (&p), processorRef (p), canvas (p)
{
    const int saved = p.getEditorWidth();                     // before the limits below resize us
    addAndMakeVisible (canvas);
    setResizable (true, true);
    setResizeLimits (kMinWidth, juce::roundToInt (kMinWidth * (double) kHeight / kWidth),
                     kMaxWidth, juce::roundToInt (kMaxWidth * (double) kHeight / kWidth));
    if (auto* c = getConstrainer())
        c->setFixedAspectRatio ((double) kWidth / (double) kHeight);
    const int w = juce::jlimit (kMinWidth, kMaxWidth, saved);
    setSize (w, juce::roundToInt (w * (double) kHeight / kWidth));
    sizeRestored = true;
    startTimerHz (30);
}

Superalloy3AudioProcessorEditor::~Superalloy3AudioProcessorEditor()
{
    stopTimer();
}

void Superalloy3AudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colours::black);
}

void Superalloy3AudioProcessorEditor::resized()
{
    const float scale = (float) getWidth() / (float) kWidth;
    canvas.setBounds (0, 0, kWidth, kHeight);
    canvas.setTransform (juce::AffineTransform::scale (scale));
    if (sizeRestored)
        processorRef.setEditorWidth (getWidth());
}

void Superalloy3AudioProcessorEditor::timerCallback()
{
    canvas.tick();
}
