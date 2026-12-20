/*
  Superalloy 3 — snapshotSuperalloy3.cpp
  Renders the real plugin editor off-screen to PNG: at rest, compressing on the
  verge, glowing (dull red, cherry, orange, white-hot), the superconductor, EQ on,
  the sidechain fold-out, and the smallest window at 1x; then times the glow
  compositor at 1x and 2x.
  Usage: snapshotSuperalloy3 <out-dir>
*/
#include <juce_gui_basics/juce_gui_basics.h>
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include <cstdio>

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    const juce::File dir (argc > 1 ? juce::String (argv[1]) : juce::File::getCurrentWorkingDirectory().getFullPathName());
    Superalloy3AudioProcessor proc;
    proc.prepareToPlay (44100.0, 512);

    struct Shot { const char* name; int metal; float drive; float gr; float tempC; bool sidechain; bool external; bool eq; int width; float scale; };
    const Shot shots[] = {
        { "rest_copper",        2,   0.0f, 0.00f,   25.0f, false, false, false, 1000, 2.0f },
        { "verge_inconel718",   11,  6.0f, 0.55f,  310.0f, false, false, false, 1000, 2.0f },
        { "glow_copper",        2,  12.0f, 2.09f,  525.0f, false, false, false, 1000, 2.0f },
        { "cherry_rene41",      14, 18.0f, 4.94f,  868.0f, false, false, false, 1000, 2.0f },
        { "orange_silver",      1,  24.0f, 8.62f,  946.8f, false, false, false, 1000, 2.0f },
        { "whitehot_iridium",   5,  24.0f, 8.62f, 1900.0f, false, false, false, 1000, 2.0f },
        { "superconductor",     0,  12.0f, 0.00f,   25.0f, false, false, false, 1000, 2.0f },
        { "eq_on_gold",         3,   9.0f, 1.31f,  430.0f, false, false, true,  1000, 2.0f },
        { "sidechain_open",     7,   9.0f, 1.23f,  420.0f, true,  true,  false, 1000, 2.0f },
        { "small_1x_copper",    2,  15.0f, 3.10f,  700.0f, false, false, false,  700, 1.0f } };

    for (const auto& s : shots)
    {
        auto set = [&] (const char* id, float v) { auto* p = proc.apvts.getParameter (id); p->setValueNotifyingHost (p->convertTo0to1 (v)); };
        set ("metal", (float) s.metal);
        set ("drive", s.drive);
        set ("key", s.external ? 1.0f : 0.0f);
        set ("eq", s.eq ? 1.0f : 0.0f);
        set ("hp_slope", s.sidechain ? 2.0f : 0.0f);
        set ("hp_freq", 120.0f);
        set ("bell_gain", s.sidechain ? 4.5f : 0.0f);
        set ("bell_freq", 3200.0f);
        set ("bell_q", 1.4f);
        proc.setEditorWidth (s.width);
        std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditorAndMakeActive());
        if (auto* e = dynamic_cast<Superalloy3AudioProcessorEditor*> (ed.get()))
            e->setMetersForSnapshot (s.gr, s.tempC, s.sidechain);
        auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, s.scale);
        juce::File f = dir.getChildFile (juce::String ("Superalloy3_gui_") + s.name + ".png");
        f.deleteFile();
        juce::FileOutputStream os (f);
        juce::PNGImageFormat().writeImageToStream (img, os);
        std::printf ("%-20s %d x %d\n", s.name, img.getWidth(), img.getHeight());
        proc.editorBeingDeleted (ed.get());
    }

    // the glow compositor: one frame per new temperature
    {
        proc.setEditorWidth (1000);
        std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditorAndMakeActive());
        if (auto* e = dynamic_cast<Superalloy3AudioProcessorEditor*> (ed.get()))
        {
            for (bool twoX : { false, true })
            {
                e->getHero().composeForTest (twoX, 2, 900.0);                  // load, decode, prepare the metal
                const double t0 = juce::Time::getMillisecondCounterHiRes();
                for (int i = 0; i < 60; ++i)
                    e->getHero().composeForTest (twoX, 2, 700.0 + i * 5.0);
                const double t1 = juce::Time::getMillisecondCounterHiRes();
                for (int i = 0; i < 6; ++i)
                    e->getHero().composeForTest (twoX, (i % 2) ? 11 : 2, 25.0);  // a metal change
                const double t2 = juce::Time::getMillisecondCounterHiRes();
                std::printf ("compose %s: %.2f ms per glow frame, %.1f ms per metal change\n", twoX ? "2x" : "1x",
                             (t1 - t0) / 60.0, (t2 - t1) / 6.0);
            }
        }
        proc.editorBeingDeleted (ed.get());
    }
    return 0;
}
