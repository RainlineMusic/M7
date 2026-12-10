#include <juce_audio_processors/juce_audio_processors.h>
#include <cmath>
#include <iostream>
#if JUCE_WINDOWS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

int main(int argc, char** argv)
{
    if (argc != 2) return 2;
    std::cout << std::unitbuf;
#if JUCE_WINDOWS
    // A crash dialog must never block an unattended scan.
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
#endif
    std::cout << "Initialise GUI\n";
    juce::ScopedJuceInitialiser_GUI gui;
    juce::VST3PluginFormat format;
    juce::OwnedArray<juce::PluginDescription> types;
    std::cout << "Scan VST3\n";
    format.findAllTypesForFile(types, juce::File(argv[1]).getFullPathName());
    if (types.size() != 1) return 3;
    juce::String error;
    std::cout << "Instantiate VST3\n";
    auto plugin = format.createInstanceFromDescription(*types[0], 48000, 127, error);
    if (!plugin) { std::cerr << error << "\n"; return 4; }
    plugin->setNonRealtime(true);
    plugin->setRateAndBufferSizeDetails(48000, 127);
    std::cout << "Prepare VST3\n";
    plugin->prepareToPlay(48000, 127);
    if (plugin->getLatencySamples()!=0) return 7;
    double energy[2]{};
    juce::AudioBuffer<float> block(2, 127);
    juce::MidiBuffer midi;
    std::cout << "Render VST3\n";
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
    std::cout << "Release VST3 resources\n";
    plugin->releaseResources();
    std::cout << "Destroy VST3 instance\n";
    plugin.reset();
    std::cout << "VST3 instance destroyed\n";
    std::cout << "VST3 stereo tail energy at 48 kHz: " << energy[0] << ", " << energy[1] << "\n";
    return energy[0] > 1e-8 && energy[1] > 1e-8 ? 0 : 6;
}
