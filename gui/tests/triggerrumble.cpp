// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "triggerrumble.h"

#include <cstdio>

int main()
{
	const struct {
		const char *name;
		uint8_t type;
		uint8_t data[10];
		uint16_t expected;
	} cases[] = {
		{ "simple feedback", 0x01, { 0, 110 }, 28270 },
		{ "simple weapon", 0x02, { 40, 80, 255 }, UINT16_MAX },
		{ "clear with leftover data", 0x05, { 255, 255, 255 }, 0 },
		{ "simple vibration", 0x06, { 15, 63, 128 }, 16191 },
		{ "simple vibration with zero frequency", 0x06, { 0, 63, 128 }, 0 },
		{ "feedback ignores inactive zones", 0x21, { 0x01, 0, 0x3a }, 24575 },
		{ "feedback handles the highest zone", 0x21, { 0, 0x02, 0, 0, 0, 0x38 }, UINT16_MAX },
		{ "feedback with no active zones", 0x21, { 0, 0, 0xff }, 0 },
		{ "weapon with two boundaries", 0x25, { 0x04, 0x01, 3 }, 32767 },
		{ "weapon with no active zones", 0x25, { 0, 0, 7 }, 0 },
		{ "vibration", 0x26, { 0x03, 0, 0x28, 0, 0, 0, 0, 0, 40 }, 49151 },
		{ "vibration with zero frequency", 0x26, { 0x03, 0, 0x38 }, 0 },
		{ "unmapped type", 0xff, { 255, 255, 255 }, 0 },
	};
	for(const auto &test : cases)
	{
		const auto actual = TriggerRumble::MapEffect(test.type, test.data);
		if(actual != test.expected)
		{
			std::fprintf(stderr, "%s: expected %u, got %u\n", test.name,
				static_cast<unsigned int>(test.expected), static_cast<unsigned int>(actual));
			return 1;
		}
	}
}
