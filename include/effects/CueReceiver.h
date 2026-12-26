#pragma once

#include <QObject>
#include <QMutex>
#include <QString>
#include <QByteArray>
#include <atomic>
#include <map>
#include <vector>
#include <chrono>

class QThread;
class QUdpSocket;

// Light cues sent over UDP by a music player (for example the youtube-music light-cues plugin).
//
// Outside a cue window the music effects keep their own beat detection. Inside a window
// ("override") only the beats listed in the cue file count, so kicks that the spectrum hides
// under other instruments still flash.
//
// Packets are small JSON datagrams on UDP port 19446 (HYPERHDR_CUE_PORT to change it):
//   {"v":1,"t":"window","id":7,"start":14.90,"end":16.00,"beats":[15.30,15.50,15.80],"now":14.20}
//   (optional "colors":["#ffd400",null,...], one per beat: a colored beat shows that color;
//    optional "lengths":[0.4,null,...] seconds at full brightness before the fade;
//    optional "blackout":true: no light at all in the window, not even the minimal backlight)
//   {"v":1,"t":"sync","now":15.42,"playing":true}
//   {"v":1,"t":"clear"}
// "now" is the song position in seconds when the packet was sent. Windows are kept until the
// song moves past them, a duplicate id replaces the earlier one. Without any packet for
// 1 second everything is cleared, so the lights never get stuck in override.
// HYPERHDR_CUE_OFFSET_MS (default 0) moves every beat earlier to make up for LED latency.
class CueReceiver
{
public:
	struct State
	{
		bool   inWindow = false;	// override is on right now
		double songTime = 0;		// estimated song position, offset included
		double lastBeat = -1;		// latest cue beat at or before songTime inside the window, -1 if none yet
		bool   hasColor = false;	// that beat has its own color:
		uint8_t red = 0, green = 0, blue = 0;
		double lastBeatLength = 0;	// seconds at full brightness (0 = just the flash)
		double distance = 1e9;		// seconds to the nearest window, before or after it (0 inside). Blackouts don't count
		bool   blackout = false;	// no light at all (never while paused)
	};

	// Starts the listener on first use; it then runs until HyperHDR exits.
	static CueReceiver& instance();

	State query();

	// True inside a blackout window. Doesn't start the listener.
	static bool isBlackout();

	void handleDatagram(const QByteArray& data, const QString& sender = QString());

private:
	CueReceiver();

	struct Beat
	{
		double  time;
		double  length;
		bool    hasColor;
		uint8_t red, green, blue;
	};

	struct Window
	{
		double start;
		double end;
		std::vector<Beat> beats;	// sorted by time
		bool blackout = false;
	};

	using Clock = std::chrono::steady_clock;

	double songTimeAt(Clock::time_point when) const;
	void   resetLocked();

	QMutex _mutex;
	bool   _hasClock = false;
	bool   _playing = false;
	double _anchorSong = 0;
	Clock::time_point _anchorTime;
	Clock::time_point _lastPacket;
	std::map<int, Window> _windows;
	double _offset = 0;
	QString _lastSender;	// for the log: who is sending cues

	QThread* _thread = nullptr;

	static std::atomic<CueReceiver*> _running;	// once started
};
