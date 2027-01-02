/* Animation4Music_PulseCycleBands.cpp
*
*  MIT License
*
*  Copyright (c) 2020-2026 awawa-dev
*
*  Project homesite: https://github.com/awawa-dev/HyperHDR
*
*  Permission is hereby granted, free of charge, to any person obtaining a copy
*  of this software and associated documentation files (the "Software"), to deal
*  in the Software without restriction, including without limitation the rights
*  to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
*  copies of the Software, and to permit persons to whom the Software is
*  furnished to do so, subject to the following conditions:
*
*  The above copyright notice and this permission notice shall be included in all
*  copies or substantial portions of the Software.

*  THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
*  IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
*  FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
*  AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
*  LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
*  OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
*  SOFTWARE.
 */

#ifndef PCH_ENABLED
	#include <algorithm>
	#include <cmath>
#endif

#include <effects/Animation4Music_PulseCycleBands.h>

namespace
{
	// first FFT bin (21.5 Hz each) of the low, mid and high band, and the end of the last one
	constexpr int    BAND_BINS[] = { 1, 12, 186, SOUNDCAP_SPECTRUM_BINS };	// up to 250 Hz, 4 kHz, 11 kHz
	constexpr float  BIN_NOISE = 2.0f / 16384.0f;	// rounding noise of the integer FFT
	constexpr double PEAK_HALF_LIFE = 8.0;			// seconds
	constexpr double PEAK_FLOOR = 0.003;			// keeps near silence from being blown up to full level
	constexpr double RELATIVE_FLOOR[] = { 0.05, 0.1, 0.02 };	// the same, against the loudest band
	constexpr double LEAK_TO_MID = 0.1;				// share of a loud bass that the FFT (it has no window function)
	constexpr double LEAK_TO_HIGH = 0.025;			// spills into the other bands; the same for mid into high
	constexpr double FADE_SECONDS = 0.12;			// time for a pulse to fade to about a third
}

Animation4Music_PulseCycleBands::Animation4Music_PulseCycleBands() :
	AnimationBaseMusic(),
	_groupCount(0),
	_internalIndex(0),
	_oldMulti(0),
	_hue(0),
	_peaks{},
	_targets{},
	_levels{},
	_lastPlay(std::chrono::steady_clock::now()),
	_lastData(_lastPlay)
{

};

EffectDefinition Animation4Music_PulseCycleBands::getDefinition()
{
	EffectDefinition ed(true, EffectFactory<Animation4Music_PulseCycleBands>);
	ed.name = AMUSIC_PULSECYCLEBANDS;
	return ed;
}

// Loudness of every band against its own recent peak, so the quieter highs pulse as strongly as the bass
void Animation4Music_PulseCycleBands::readBands(const SoundCaptureResult& result, double elapsed)
{
	float spectrum[SOUNDCAP_SPECTRUM_BINS];
	result.GetSpectrum(spectrum, SOUNDCAP_SPECTRUM_BINS);

	double bands[BANDS];
	for (int band = 0; band < BANDS; band++)
	{
		double energy = 0;
		for (int i = BAND_BINS[band]; i < BAND_BINS[band + 1]; i++)
		{
			const double magnitude = std::max(spectrum[i] - BIN_NOISE, 0.0f);
			energy += magnitude * magnitude;
		}
		bands[band] = std::sqrt(energy);
	}

	// without this, a lone bass drum would light the mid and high lamps as well
	bands[2] = std::max(bands[2] - (bands[0] + bands[1]) * LEAK_TO_HIGH, 0.0);
	bands[1] = std::max(bands[1] - bands[0] * LEAK_TO_MID, 0.0);

	for (int band = 0; band < BANDS; band++)
		_peaks[band] = std::max(bands[band], _peaks[band] * std::pow(0.5, elapsed / PEAK_HALF_LIFE));

	const double loudest = std::max({ _peaks[0], _peaks[1], _peaks[2] });

	for (int band = 0; band < BANDS; band++)
	{
		// squared: more contrast between the pulses and a sustained sound
		const double level = bands[band] / std::max({ _peaks[band], PEAK_FLOOR, loudest * RELATIVE_FLOOR[band] });
		_targets[band] = level * level;
	}
}

bool Animation4Music_PulseCycleBands::Play(HyperImage& /*painter*/)
{
	if (hasResult == nullptr)
		return false;

	const auto now = std::chrono::steady_clock::now();

	bool newData = false;
	auto r = hasResult(this, _internalIndex, nullptr, nullptr, &newData, &_oldMulti);

	if (r != nullptr && newData)
	{
		// only a new FFT frame (2) carries a new spectrum, not the smoothing steps in between
		if (_oldMulti == 2)
		{
			readBands(*r, std::chrono::duration<double>(now - _lastData).count());
			_lastData = now;
		}

		// the beats are those of the overall volume, as in the other COLOR CYCLE pulses
		const int value = r->getValue(_oldMulti);
		if (value >= 0)
			_hue = _wheel.update(value);
	}

	const double fade = std::exp(-std::chrono::duration<double>(now - _lastPlay).count() / FADE_SECONDS);
	_lastPlay = now;
	for (int band = 0; band < BANDS; band++)
		_levels[band] = std::max(_targets[band], _levels[band] * fade);

	return true;
}

// Called after every Play()
bool Animation4Music_PulseCycleBands::hasLedData(QVector<ColorRgb>& buffer)
{
	const int count = static_cast<int>(buffer.size());

	// a colored cue beat: every lamp shows that color
	uint8_t cueRed, cueGreen, cueBlue;
	if (_wheel.cueColor(cueRed, cueGreen, cueBlue))
	{
		for (int i = 0; i < count; i++)
			buffer[i] = ColorRgb(cueRed, cueGreen, cueBlue);
		return true;
	}

	// the layout can be a moment behind when the number of lamps changes
	const bool grouped = static_cast<int>(_groups.size()) == count;
	const int groupCount = grouped ? _groupCount : count;
	const int shift = static_cast<int>(_wheel.jumps() % BANDS);

	for (int i = 0; i < count; i++)
	{
		const int group = grouped ? _groups[i] : i;

		double hue = _hue + (360.0 * group) / groupCount;
		while (hue >= 360.0)
			hue -= 360.0;

		// every jump hands the band of a group over to the next one
		const int band = (group + BANDS - shift) % BANDS;
		const double level = _wheel.cueLevel(_levels[band]);

		uint8_t red, green, blue;
		ColorRgb::hsv2rgb((uint16_t)hue, 255, static_cast<uint8_t>(255.0 * level + 0.5), red, green, blue);
		buffer[i] = ColorRgb(red, green, blue);
	}

	return true;
}

bool Animation4Music_PulseCycleBands::isRegistered = hyperhdr::effects::REGISTER_EFFECT(Animation4Music_PulseCycleBands::getDefinition());
