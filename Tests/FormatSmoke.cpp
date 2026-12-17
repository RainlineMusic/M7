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
    if (types.size() != 1 || types[0]->name != "R7 Verb") return 3;
    juce::String error;
    std::cout << "Instantiate VST3\n";
    auto plugin = format.createInstanceFromDescription(*types[0], 48000, 127, error);
    if (!plugin) { std::cerr << error << "\n"; return 4; }
    plugin->setNonRealtime(true);
    for (auto config : {std::pair<int,int>{48000,127}, {96000,2048}})
    {
        const auto [rate, frames] = config;
        plugin->setRateAndBufferSizeDetails(rate, frames);
        std::cout << "Prepare VST3 " << rate << " Hz / " << frames << " samples\n";
        plugin->prepareToPlay(rate, frames);
        if (plugin->getLatencySamples()!=0) return 7;
        double energy[2]{};
        juce::AudioBuffer<float> block(2, frames);
        juce::MidiBuffer midi;
        std::cout << "Render VST3\n";
        for (int pos = 0; pos < rate; pos += frames)
        {
            block.clear();
            if (pos == 0) block.setSample(0, 0, 1.0f);
            plugin->processBlock(block, midi);
            for (int c = 0; c < 2; ++c)
                for (int j = 0; j < block.getNumSamples(); ++j)
                {
                    const auto x = block.getSample(c, j);
                    if (!std::isfinite(x)) return 5;
                    if (pos+j==0 && std::abs(x-(c==0?1.f:0.f))>1.e-6f)return 8;
                    if (pos+j>0) energy[c] += double(x) * x;
                }
        }
        std::cout << "Release VST3 resources\n";
        plugin->releaseResources();
        std::cout << "VST3 stereo tail energy: " << energy[0] << ", " << energy[1] << "\n";
        if (energy[0] != 0 || energy[1] != 0) return 6;
    }
    std::cout << "Destroy VST3 instance\n";
    plugin.reset();
    std::cout << "VST3 instance destroyed\n";
    return 0;
}
