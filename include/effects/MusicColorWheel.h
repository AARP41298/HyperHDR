#pragma once

#ifndef PCH_ENABLED
	#include <algorithm>
	#include <chrono>
	#include <cmath>
	#include <cstdint>
#endif

#include <effects/CueReceiver.h>

// Shared color logic of the COLOR CYCLE music effects.
//
// The hue drifts around the color wheel (faster when the music is louder) and jumps ahead on beats.
// A beat is detected relative to the song itself: a sample clearly above the recent average loudness
// that is rising. So quiet or heavily compressed songs change color as well as loud, punchy ones.
// If no beat is found for a while, the color steps anyway, so it never stays on one color.
//
// Inside a light cue window (see CueReceiver) the self-detected beats are ignored: the color jumps
// and the lamps flash at full brightness only on the cue's beats, then fade down to a dimmed
// spectrum, so kicks hidden under other instruments still stand out. A cue beat with its own color
// (a song that sings "yellow") shows that color instead, until the next cue beat. The spectrum
// fades to and from its dimmed level just outside the window, as a jump would look like a beat, and
// the last flash fades out past its end. In a blackout
// window the lamps are off, whatever beats it has.
class MusicColorWheel
{
public:
	// value: the current sound level 0..255. Returns the hue in degrees, 0..360.
	// Use level() afterwards for the brightness.
	double update(int value)
	{
		_level = std::min(std::max(value, 0), 255);
		using namespace std::chrono;

		const auto now = steady_clock::now();
		if (!_started)
		{
			_started = true;
			_lastUpdate = now;
			_lastJump = now;
			_average = value;
		}

		const double elapsed = std::min(duration<double>(now - _lastUpdate).count(), 0.5);
		_lastUpdate = now;

		// recent average loudness (about 1.5 s memory)
		const double alpha = std::min(1.0, elapsed / AVERAGE_SECONDS);
		_average += (value - _average) * alpha;

		// drift: slow in quiet parts, faster when loud
		_hue += (DRIFT_MIN + (DRIFT_MAX - DRIFT_MIN) * (value / 255.0)) * elapsed;

		const CueReceiver::State cue = CueReceiver::instance().query();
		if (cue.inWindow)
		{
			updateCue(cue, now, elapsed);
			_lastValue = value;
			return wrap();
		}
		_lastCueBeat = -1;
		leaveCue(cue.distance, elapsed);

		const bool rising = value > _lastValue;
		const bool aboveAverage = value >= MIN_LEVEL && value >= _average * BEAT_RATIO + BEAT_MARGIN;
		const auto sinceJump = now - _lastJump;

		if ((rising && aboveAverage && sinceJump >= BEAT_COOLDOWN) || (value >= MIN_LEVEL && sinceJump >= MAX_WITHOUT_JUMP))
		{
			jump();
			_lastJump = now;
		}
		_lastValue = value;
		_level = static_cast<int>(255.0 * cueLevel(_level / 255.0) + 0.5);

		return wrap();
	}

	// Brightness 0..255 for the last update().
	int level() const
	{
		return _level;
	}

	// Number of color jumps so far, for effects that move something else on the same beats.
	uint32_t jumps() const
	{
		return _jumps;
	}

	// True while a colored cue beat is showing: its color at the current brightness.
	bool cueColor(uint8_t& red, uint8_t& green, uint8_t& blue) const
	{
		if (!_hasCueColor)
			return false;
		red = static_cast<uint8_t>(_cueRed * _level / 255);
		green = static_cast<uint8_t>(_cueGreen * _level / 255);
		blue = static_cast<uint8_t>(_cueBlue * _level / 255);
		return true;
	}

	// For effects that draw their own spectrum: its levels (0..1) go through cueLevel(). In and near
	// a cue window they are dimmed between the beats, raised by their flash, and 0 in a blackout.
	double cueLevel(double spectrum) const
	{
		return _blackout ? 0.0 : std::max(spectrum * _dim, _flash);
	}

	// The same as cueColor(), at full brightness.
	bool cueFullColor(uint8_t& red, uint8_t& green, uint8_t& blue) const
	{
		if (!_hasCueColor)
			return false;
		red = static_cast<uint8_t>(_cueRed);
		green = static_cast<uint8_t>(_cueGreen);
		blue = static_cast<uint8_t>(_cueBlue);
		return true;
	}

private:
	void jump()
	{
		_hue += BEAT_JUMP;
		_jumps++;
	}

	// Outside the windows: back to the plain spectrum, the closer to a window the dimmer
	void leaveCue(double distance, double elapsed)
	{
		_blackout = false;
		_dim = CUE_SPECTRUM + (1.0 - CUE_SPECTRUM) * std::min(1.0, distance / CUE_FADE);
		fadeFlash(elapsed);
	}

	// The last flash of a window that has ended. It keeps its color, if it has one, while it can be seen.
	void fadeFlash(double elapsed)
	{
		_flash *= std::exp(-elapsed / CUE_DECAY);
		if (_flash < 0.01)
			_flash = 0;
		if (_flash <= _level / 255.0 * _dim)
			_hasCueColor = false;
	}

	void updateCue(const CueReceiver::State& cue, std::chrono::steady_clock::time_point now, double elapsed)
	{
		if (cue.lastBeat >= 0 && cue.lastBeat != _lastCueBeat)
		{
			if (!cue.hasColor)
				jump();
			_lastJump = now;
			_lastCueBeat = cue.lastBeat;
			_hasCueColor = cue.hasColor;
			_cueRed = cue.red;
			_cueGreen = cue.green;
			_cueBlue = cue.blue;
		}

		_dim = CUE_SPECTRUM;
		_blackout = cue.blackout;

		// flash on the cue beat (held at full brightness for the beat's length, if it has one),
		// fading down to a dimmed spectrum between beats
		if (cue.blackout)
		{
			_flash = 0;
			_hasCueColor = false;
		}
		else if (cue.lastBeat < 0)
			fadeFlash(elapsed);
		else
		{
			const double sinceEnd = cue.songTime - (cue.lastBeat + cue.lastBeatLength);
			_flash = sinceEnd <= 0 ? 1.0 : std::exp(-sinceEnd / CUE_DECAY);
		}

		_level = static_cast<int>(255.0 * cueLevel(_level / 255.0) + 0.5);
	}

	double wrap()
	{
		while (_hue >= 360.0)
			_hue -= 360.0;
		return _hue;
	}

	static constexpr double DRIFT_MIN = 6.0;		// degrees per second in silence (one turn per minute)
	static constexpr double DRIFT_MAX = 30.0;		// degrees per second at full level
	static constexpr double BEAT_JUMP = 60.0;		// color step on a beat
	static constexpr double AVERAGE_SECONDS = 1.5;
	static constexpr double BEAT_RATIO = 1.25;		// a beat is 25% above the recent average...
	static constexpr double BEAT_MARGIN = 8.0;		// ...plus a little, so noise doesn't count
	static constexpr int    MIN_LEVEL = 25;			// ignore near silence
	static constexpr std::chrono::milliseconds BEAT_COOLDOWN{ 300 };
	static constexpr std::chrono::milliseconds MAX_WITHOUT_JUMP{ 2000 };
	static constexpr double CUE_DECAY = 0.12;		// seconds for a cue flash to fade to about a third
	static constexpr double CUE_SPECTRUM = 0.3;		// spectrum level kept between cue beats
	static constexpr double CUE_FADE = 0.3;			// seconds to dim before a window, and to come back after it

	bool	_started = false;
	double	_hue = 0;
	uint32_t _jumps = 0;
	double	_average = 0;
	int		_lastValue = 0;
	int		_level = 0;
	double	_lastCueBeat = -1;
	bool	_hasCueColor = false;
	int		_cueRed = 0, _cueGreen = 0, _cueBlue = 0;
	bool	_blackout = false;
	double	_dim = 1.0;				// level of the spectrum
	double	_flash = 0;				// 0..1, of the last cue beat
	std::chrono::steady_clock::time_point _lastUpdate;
	std::chrono::steady_clock::time_point _lastJump;
};
