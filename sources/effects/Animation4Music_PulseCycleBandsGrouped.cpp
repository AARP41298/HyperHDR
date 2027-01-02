/* Animation4Music_PulseCycleBandsGrouped.cpp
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
	#include <numeric>
#endif

#include <effects/Animation4Music_PulseCycleBandsGrouped.h>

namespace
{
	constexpr double MIN_OVERLAP = 0.01;	// of the smaller lamp, so lamps that just touch stay apart

	bool overlap(const LedString::Led& a, const LedString::Led& b)
	{
		const double width = std::min(a.maxX_frac, b.maxX_frac) - std::max(a.minX_frac, b.minX_frac);
		const double height = std::min(a.maxY_frac, b.maxY_frac) - std::max(a.minY_frac, b.minY_frac);
		const double areaA = (a.maxX_frac - a.minX_frac) * (a.maxY_frac - a.minY_frac);
		const double areaB = (b.maxX_frac - b.minX_frac) * (b.maxY_frac - b.minY_frac);

		return width > 0 && height > 0 && width * height > MIN_OVERLAP * std::min(areaA, areaB);
	}
}

EffectDefinition Animation4Music_PulseCycleBandsGrouped::getDefinition()
{
	EffectDefinition ed(true, EffectFactory<Animation4Music_PulseCycleBandsGrouped>);
	ed.name = AMUSIC_PULSECYCLEBANDSGROUPED;
	return ed;
}

// Lamps that overlap, directly or through others in between, form one group
void Animation4Music_PulseCycleBandsGrouped::setLedLayout(const std::vector<LedString::Led>& leds)
{
	const int count = static_cast<int>(leds.size());

	_groups.assign(count, -1);
	_groupCount = 0;

	std::vector<int> pending;
	for (int first = 0; first < count; first++)
	{
		if (_groups[first] >= 0)
			continue;

		_groups[first] = _groupCount;
		pending.push_back(first);
		while (!pending.empty())
		{
			const int lamp = pending.back();
			pending.pop_back();
			for (int other = first + 1; other < count; other++)
				if (_groups[other] < 0 && overlap(leds[lamp], leds[other]))
				{
					_groups[other] = _groupCount;
					pending.push_back(other);
				}
		}
		_groupCount++;
	}

	// a layout where everything overlaps (like a strip with overlapping LEDs) would leave a single band
	if (_groupCount == 1)
	{
		std::iota(_groups.begin(), _groups.end(), 0);
		_groupCount = count;
	}
}

bool Animation4Music_PulseCycleBandsGrouped::isRegistered = hyperhdr::effects::REGISTER_EFFECT(Animation4Music_PulseCycleBandsGrouped::getDefinition());
