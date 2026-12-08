// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#pragma once

#include <cstdint>

namespace TriggerRumble
{
inline uint16_t ScaleZoneStrength(unsigned int strength)
{
	return static_cast<uint16_t>(strength * UINT16_MAX / 8);
}

inline uint16_t MaxZoneStrength(const uint8_t *data)
{
	const uint16_t zones = data[0] | (uint16_t{data[1]} << 8);
	const uint32_t strengths = uint32_t{data[2]} | (uint32_t{data[3]} << 8)
		| (uint32_t{data[4]} << 16) | (uint32_t{data[5]} << 24);
	unsigned int peak = 0;
	for(unsigned int zone = 0; zone < 10; ++zone)
	{
		if(!(zones & (1u << zone)))
			continue;
		const unsigned int strength = ((strengths >> (3 * zone)) & 7) + 1;
		if(strength > peak)
			peak = strength;
	}
	return ScaleZoneStrength(peak);
}

// Effect IDs and payloads follow the DualSense FFB modes linked in controllermanager.cpp.
// See the mode enum and factories at https://gist.github.com/Nielk1/6d54cc2c00d2201ccb8c2720ad7538db
// Off, Simple Feedback and Simple Vibration are also shown in SDL's testgamecontroller.c:
// https://github.com/libsdl-org/SDL/blob/release-2.24.1/test/testgamecontroller.c#L269-L288
inline uint16_t MapEffect(uint8_t type, const uint8_t *data)
{
	switch(type)
	{
		case 0x01: // Simple Feedback: byte 1 is the resistance strength.
			return data[1] * 257u;
		case 0x02: // Simple Weapon: byte 2 is the resistance strength.
			return data[2] * 257u;
		case 0x05: // Off, also used by Chiaki to clear a controller's effects.
			return 0;
		case 0x06: // Simple Vibration: byte 0 is frequency, byte 1 is amplitude.
			return data[0] ? data[1] * 257u : 0;
		case 0x21: // Feedback: packed per-zone resistance strengths.
			return MaxZoneStrength(data);
		case 0x25: // Weapon: two boundary zones and one 3-bit strength.
			return (data[0] || (data[1] & 0x03)) ? ScaleZoneStrength((data[2] & 7) + 1) : 0;
		case 0x26: // Vibration: packed per-zone amplitudes and frequency at byte 8.
			return data[8] ? MaxZoneStrength(data) : 0;
		default: // Unmapped effects stay silent.
			return 0;
	}
}
}
