#pragma once

#include "PluginProcessor.h"
#include "gui/Theme.h"
#include "gui/Components.h"
#include "gui/SequencerPanel.h"

class MorphemeEditor final : public juce::AudioProcessorEditor,
                             public juce::FileDragAndDropTarget,
                             public juce::DragAndDropContainer,
                             private juce::ChangeListener,
                             private juce::Timer
{
public:
    explicit MorphemeEditor (MorphemeProcessor&);
    ~MorphemeEditor() override;

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    bool keyStateChanged (bool isKeyDown) override;

    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int x, int y) override;
    void fileDragEnter (const juce::StringArray&, int, int) override { dragOver = true; repaint(); }
    void fileDragExit (const juce::StringArray&) override { dragOver = false; repaint(); }

    /** For the snapshot tool. */
    void showTab (int index);

    static constexpr int baseWidth = 1240, baseHeight = 860;

private:
    class Content;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;

    MorphemeProcessor& proc;
    morpheme::ui::MorphemeLookAndFeel lnf;
    std::unique_ptr<Content> content;
    juce::TooltipWindow tooltips { nullptr, 700 };
    bool dragOver = false, previewHeld = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MorphemeEditor)
};
