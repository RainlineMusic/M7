#include <juce_audio_processors/juce_audio_processors.h>
#include <cmath>
#include <iostream>

int main(int argc, char** argv)
{
    if (argc != 2) return 2;
    juce::ScopedJuceInitialiser_GUI gui;
    juce::VST3PluginFormat format;
    juce::OwnedArray<juce::PluginDescription> types;
    format.findAllTypesForFile(types, juce::File(argv[1]).getFullPathName());
    if (types.size() != 1) return 3;
    juce::String error;
    auto plugin = format.createInstanceFromDescription(*types[0], 48000, 127, error);
    if (!plugin) { std::cerr << error << "\n"; return 4; }
    plugin->setNonRealtime(true);
    plugin->setRateAndBufferSizeDetails(48000, 127);
    plugin->prepareToPlay(48000, 127);
    if (plugin->getLatencySamples()!=0) return 7;
    double energy[2]{};
    juce::AudioBuffer<float> block(2, 127);
    juce::MidiBuffer midi;
    for (int i = 0; i < 400; ++i)
    {
        block.clear();
        if (i == 0) block.setSample(0, 0, 1.0f);
        plugin->processBlock(block, midi);
        for (int c = 0; c < 2; ++c)
            for (int j = 0; j < block.getNumSamples(); ++j)
            {
                const auto x = block.getSample(c, j);
                if (!std::isfinite(x)) return 5;
                if (i > 0) energy[c] += double(x) * x;
            }
    }
    plugin->releaseResources();
    std::cout << "VST3 stereo tail energy at 48 kHz: " << energy[0] << ", " << energy[1] << "\n";
    return energy[0] > 1e-8 && energy[1] > 1e-8 ? 0 : 6;
}
