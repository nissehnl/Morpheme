#include <juce_gui_basics/juce_gui_basics.h>
class SnapshotApp final : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return "MorphemeSnapshot"; }
    const juce::String getApplicationVersion() override { return "1.0"; }
    void initialise (const juce::String&) override { quit(); }
    void shutdown() override {}
};
START_JUCE_APPLICATION (SnapshotApp)
