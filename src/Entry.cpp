#include "Processor.h"

#if SHOOTER_WEB_EDITOR
juce::AudioProcessor* createShooterWithWebEditor();
#endif

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
   #if SHOOTER_WEB_EDITOR
    return createShooterWithWebEditor();
   #else
    return new shooter::ShooterAudioProcessor();
   #endif
}
