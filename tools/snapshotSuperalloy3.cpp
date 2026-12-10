/*
  Superalloy 3 — snapshotSuperalloy3.cpp
  Renders the real plugin editor off-screen to PNG: the face at rest, compressing
  on the verge, glowing, the superconductor, and the sidechain fold-out.
  Usage: snapshotSuperalloy3 <out-dir>
*/
#include <juce_gui_basics/juce_gui_basics.h>
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    const juce::File dir (argc > 1 ? juce::String (argv[1]) : juce::File::getCurrentWorkingDirectory().getFullPathName());
    Superalloy3AudioProcessor proc;
    proc.prepareToPlay (44100.0, 512);

    struct Shot { const char* name; int metal; float drive; float gr; float tempC; bool sidechain; bool external; };
    const Shot shots[] = {
        { "rest_copper",      2,   0.0f, 0.00f,   25.0f, false, false },
        { "verge_inconel718", 11,  6.0f, 0.55f,  310.0f, false, false },
        { "glow_copper",      2,  12.0f, 2.09f,  525.0f, false, false },
        { "cherry_rene41",    14, 18.0f, 4.94f,  868.0f, false, false },
        { "orange_silver",    1,  24.0f, 8.62f,  946.8f, false, false },
        { "superconductor",   0,  12.0f, 0.00f,   25.0f, false, false },
        { "sidechain_open",   7,   9.0f, 1.23f,  420.0f, true,  true  } };

    for (const auto& s : shots)
    {
        auto set = [&] (const char* id, float v) { auto* p = proc.apvts.getParameter (id); p->setValueNotifyingHost (p->convertTo0to1 (v)); };
        set ("metal", (float) s.metal);
        set ("drive", s.drive);
        set ("key", s.external ? 1.0f : 0.0f);
        set ("hp_slope", s.sidechain ? 2.0f : 0.0f);
        set ("hp_freq", 120.0f);
        set ("bell_gain", s.sidechain ? 4.5f : 0.0f);
        set ("bell_freq", 3200.0f);
        set ("bell_q", 1.4f);
        std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditorAndMakeActive());
        if (auto* e = dynamic_cast<Superalloy3AudioProcessorEditor*> (ed.get()))
            e->setMetersForSnapshot (s.gr, s.tempC, s.sidechain);
        auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 2.0f);
        juce::File f = dir.getChildFile (juce::String ("Superalloy3_gui_") + s.name + ".png");
        f.deleteFile();
        juce::FileOutputStream os (f);
        juce::PNGImageFormat().writeImageToStream (img, os);
        proc.editorBeingDeleted (ed.get());
    }
    return 0;
}
