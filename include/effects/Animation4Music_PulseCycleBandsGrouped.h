#pragma once

#include <effects/Animation4Music_PulseCycleBands.h>

#define AMUSIC_PULSECYCLEBANDSGROUPED "Music: fullscreen pulse (COLOR CYCLE, LOW-MID-HIGH LAMPS, GROUPED)"

// Like COLOR CYCLE, LOW-MID-HIGH LAMPS, but lamps that overlap in the LED layout count as one:
// same band, same color.
class Animation4Music_PulseCycleBandsGrouped : public Animation4Music_PulseCycleBands
{
public:

	void setLedLayout(const std::vector<LedString::Led>& leds) override;

	static EffectDefinition getDefinition();

private:
	static bool isRegistered;

};
