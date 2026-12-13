// IDs observed on the ProBook x360 435 G7. Check ACPI before probing and
// the HID descriptor before issuing reset or power commands.
#ifndef PROBOOK_ELAN_H
#define PROBOOK_ELAN_H

#include <string.h>

namespace ProBookELAN {

inline bool
MatchesACPI(const char* hid, const char* cid)
{
	return hid != nullptr && cid != nullptr && strcmp(cid, "PNP0C50") == 0
		&& (strcmp(hid, "ELAN071B") == 0 || strcmp(hid, "ELAN2513") == 0);
}


inline bool
MatchesDescriptor(unsigned vendor, unsigned product)
{
	// The inventory provides two sets of IDs, not a per-device mapping.
	return vendor == 0x04f3 && (product == 0x312c || product == 0x2ad8);
}

} // namespace ProBookELAN

#endif
