/* CueReceiver.cpp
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

#include <QCoreApplication>
#include <QThread>
#include <QUdpSocket>
#include <QHostAddress>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QMutexLocker>
#include <algorithm>

#include <effects/CueReceiver.h>

namespace
{
	constexpr quint16 DEFAULT_PORT = 19446;
	constexpr double  PACKET_TIMEOUT = 1.0;	// seconds without packets before everything is cleared
	constexpr double  KEEP_PAST = 1.0;		// seconds a finished window is kept (small backward seeks)

	// "#rrggbb" -> true and the components
	bool parseColor(const QString& text, uint8_t& red, uint8_t& green, uint8_t& blue)
	{
		if (text.size() != 7 || text[0] != '#')
			return false;
		bool ok = false;
		const uint value = text.mid(1).toUInt(&ok, 16);
		if (!ok)
			return false;
		red = static_cast<uint8_t>((value >> 16) & 0xFF);
		green = static_cast<uint8_t>((value >> 8) & 0xFF);
		blue = static_cast<uint8_t>(value & 0xFF);
		return true;
	}
}

std::atomic<CueReceiver*> CueReceiver::_running{ nullptr };

bool CueReceiver::isBlackout()
{
	CueReceiver* receiver = _running;
	return receiver != nullptr && receiver->query().blackout;
}

CueReceiver& CueReceiver::instance()
{
	// Never destroyed: the effects may still ask while HyperHDR shuts down.
	static CueReceiver* receiver = new CueReceiver();
	return *receiver;
}

CueReceiver::CueReceiver()
{
	bool ok = false;
	int port = qEnvironmentVariableIntValue("HYPERHDR_CUE_PORT", &ok);
	if (!ok || port <= 0 || port > 65535)
		port = DEFAULT_PORT;

	const int offsetMs = qEnvironmentVariableIntValue("HYPERHDR_CUE_OFFSET_MS", &ok);
	_offset = ok ? offsetMs / 1000.0 : 0.0;

	_thread = new QThread();
	_thread->setObjectName("CueReceiver");

	QObject* worker = new QObject();
	worker->moveToThread(_thread);

	QObject::connect(_thread, &QThread::started, worker, [this, worker, port]() {
		auto socket = new QUdpSocket(worker);
		if (!socket->bind(QHostAddress::AnyIPv4, static_cast<quint16>(port)))
		{
			qWarning("CueReceiver: cannot listen on UDP port %d: %s", port, qPrintable(socket->errorString()));
			return;
		}
		qInfo("CueReceiver: listening for light cues on UDP port %d", port);

		QObject::connect(socket, &QUdpSocket::readyRead, worker, [this, socket]() {
			while (socket->hasPendingDatagrams())
			{
				QByteArray data;
				QHostAddress address;
				quint16 senderPort = 0;
				data.resize(static_cast<int>(socket->pendingDatagramSize()));
				socket->readDatagram(data.data(), data.size(), &address, &senderPort);
				handleDatagram(data, QString("%1:%2").arg(address.toString()).arg(senderPort));
			}
		});
	});
	QObject::connect(_thread, &QThread::finished, worker, &QObject::deleteLater);

	if (auto app = QCoreApplication::instance(); app != nullptr)
	{
		QObject::connect(app, &QCoreApplication::aboutToQuit, _thread, [this]() {
			_thread->quit();
			_thread->wait(1000);
		}, Qt::DirectConnection);
	}

	_thread->start();
	_running = this;
}

void CueReceiver::handleDatagram(const QByteArray& data, const QString& sender)
{
	QJsonParseError error;
	const QJsonDocument doc = QJsonDocument::fromJson(data, &error);
	if (error.error != QJsonParseError::NoError || !doc.isObject())
	{
		qWarning("CueReceiver: ignored a packet that is not JSON from %s", qPrintable(sender));
		return;
	}

	const QJsonObject msg = doc.object();
	const QString type = msg["t"].toString();
	const auto now = Clock::now();

	QMutexLocker locker(&_mutex);

	if (!sender.isEmpty() && sender != _lastSender)
	{
		qInfo("CueReceiver: receiving light cues from %s", qPrintable(sender));
		_lastSender = sender;
	}
	_lastPacket = now;

	if (type == "clear")
	{
		resetLocked();
		return;
	}

	if (msg.contains("now"))
	{
		_anchorSong = msg["now"].toDouble();
		_anchorTime = now;
		_hasClock = true;
	}

	if (msg.contains("playing"))
		_playing = msg["playing"].toBool();
	else if (type == "window")
		_playing = true;

	if (type == "window")
	{
		Window window;
		window.start = msg["start"].toDouble();
		window.end = msg["end"].toDouble();
		window.blackout = msg["blackout"].toBool();
		const QJsonArray beats = msg["beats"].toArray();
		const QJsonArray colors = msg["colors"].toArray();
		const QJsonArray lengths = msg["lengths"].toArray();
		for (int i = 0; i < beats.size(); i++)
		{
			Beat beat{ beats[i].toDouble(), 0.0, false, 0, 0, 0 };
			if (i < lengths.size() && lengths[i].isDouble())
				beat.length = std::max(0.0, lengths[i].toDouble());
			if (i < colors.size() && colors[i].isString())
				beat.hasColor = parseColor(colors[i].toString(), beat.red, beat.green, beat.blue);
			window.beats.push_back(beat);
		}
		std::sort(window.beats.begin(), window.beats.end(),
			[](const Beat& a, const Beat& b) { return a.time < b.time; });

		if (window.end > window.start)
		{
			const int id = msg["id"].toInt();
			const bool known = _windows.count(id) > 0;
			if (!known)
				qInfo("CueReceiver: window %d, %.2f-%.2f s, %d beats%s (song at %.2f s)",
					id, window.start, window.end, static_cast<int>(window.beats.size()),
					window.blackout ? ", blackout" : "", msg["now"].toDouble());
			_windows[id] = std::move(window);
		}
	}

	// drop windows the song has moved past
	if (_hasClock)
	{
		const double song = songTimeAt(now);
		for (auto it = _windows.begin(); it != _windows.end();)
		{
			if (it->second.end + KEEP_PAST < song)
				it = _windows.erase(it);
			else
				++it;
		}
	}
}

double CueReceiver::songTimeAt(Clock::time_point when) const
{
	double song = _anchorSong;
	if (_playing)
		song += std::chrono::duration<double>(when - _anchorTime).count();
	return song;
}

void CueReceiver::resetLocked()
{
	_windows.clear();
	_hasClock = false;
	_playing = false;
}

CueReceiver::State CueReceiver::query()
{
	State state;
	const auto now = Clock::now();

	QMutexLocker locker(&_mutex);

	if (!_hasClock)
		return state;

	if (std::chrono::duration<double>(now - _lastPacket).count() > PACKET_TIMEOUT)
	{
		resetLocked();
		return state;
	}

	state.songTime = songTimeAt(now) + _offset;

	for (const auto& [id, window] : _windows)
	{
		if (!window.blackout)
			state.distance = std::min(state.distance, std::max({ window.start - state.songTime, state.songTime - window.end, 0.0 }));

		if (state.songTime < window.start || state.songTime >= window.end)
			continue;

		state.inWindow = true;
		state.blackout = state.blackout || (window.blackout && _playing);
		auto it = std::upper_bound(window.beats.begin(), window.beats.end(), state.songTime,
			[](double time, const Beat& beat) { return time < beat.time; });
		if (it != window.beats.begin())
		{
			const Beat& beat = *std::prev(it);
			if (beat.time > state.lastBeat)
			{
				state.lastBeat = beat.time;
				state.hasColor = beat.hasColor;
				state.red = beat.red;
				state.green = beat.green;
				state.blue = beat.blue;
				state.lastBeatLength = beat.length;
			}
		}
	}

	return state;
}
