#pragma once

#ifndef PCH_ENABLED
	#include <chrono>
	#include <vector>
	#include <QVector>
#endif

#include <effects/AnimationBaseMusic.h>
#include <effects/MusicColorWheel.h>

#define AMUSIC_PULSECYCLEBANDS "Music: fullscreen pulse (COLOR CYCLE, LOW-MID-HIGH LAMPS)"

// Like COLOR CYCLE, EACH LAMP, but the lamps don't share the overall volume: they are split into
// low, mid and high frequencies (lamp 1 low, lamp 2 mid, lamp 3 high, lamp 4 low...) and each one
// pulses with its own band. On every beat that makes the colors jump (see MusicColorWheel), the
// bands also move on to the next lamp.
class Animation4Music_PulseCycleBands : public AnimationBaseMusic
{
public:

	Animation4Music_PulseCycleBands();

	bool Play(HyperImage& painter) override;
	bool hasLedData(QVector<ColorRgb>& buffer) override;

	static EffectDefinition getDefinition();

protected:
	// For effects that let several lamps act as one: the group of every lamp, numbered from 0.
	// Empty: every lamp on its own.
	std::vector<int> _groups;
	int		 _groupCount;

private:
	static constexpr int BANDS = 3;

	void readBands(const SoundCaptureResult& result, double elapsed);

	uint32_t _internalIndex;
	int 	 _oldMulti;

	MusicColorWheel _wheel;
	double	 _hue;

	double	 _peaks[BANDS];		// recent peak of each band
	double	 _targets[BANDS];	// 0..1, from the last sound data
	double	 _levels[BANDS];	// 0..1, as shown: follows the target up at once, fades down
	std::chrono::steady_clock::time_point _lastPlay;
	std::chrono::steady_clock::time_point _lastData;

private:
	static bool isRegistered;

};
