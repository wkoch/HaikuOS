// Login setup of the ProBook image, run once the desktop starts. Every choice
// is written once, so changes made later in Haiku's preferences are kept.
//   (no argument)  apply keyboard, touchpad, power mode and shortcuts
//   --menu         open the Deskbar menu (used by the Windows+M shortcut)
//   --modo         print the power mode in use
#include <File.h>
#include <FindDirectory.h>
#include <Input.h>
#include <InterfaceDefs.h>
#include <List.h>
#include <Message.h>
#include <Messenger.h>
#include <Path.h>
#include <String.h>
#include <scheduler.h>

#include <initializer_list>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <string>

static const char* kLauncher = "/boot/system/apps/QuickLaunch";
static const char* kSelf = "/boot/system/bin/probook-sessao";
static const char* kAbnt2 = "/boot/system/data/Keymaps/Brazilian (ABNT2)";
static const int32 kSpace = 0x5e;
static const int32 kKeyM = 0x52;
// Haiku's default is 65536. The precision touchpad mode needs about twice that.
static const int32 kDefaultSpeed = 65536;
static const int32 kTouchpadSpeed = 131072;


// The modifier columns of the preferences: shift, control, command, option.
static BMessage
Modifiers(uint32 wanted)
{
	static const uint32 kKeys[] = {B_SHIFT_KEY, B_CONTROL_KEY, B_COMMAND_KEY,
		B_OPTION_KEY};
	BMessage tester;
	tester.AddString("class", "MinMatchFieldTester");
	for (uint32 key : kKeys) {
		const bool held = key == wanted;
		BMessage column;
		column.AddString("class", "HasBitsFieldTester");
		column.AddInt32("rqBits", held ? key : 0);
		column.AddInt32("fbBits", held ? 0 : key);
		tester.AddMessage("mSlave", &column);
	}
	tester.AddInt32("mMin", 4);
	return tester;
}


static BMessage
Shortcut(uint32 modifier, int32 key, const char* program,
	const char* argument = nullptr)
{
	BString command(program);
	BMessage actuator;
	actuator.AddString("class", "LaunchCommandActuator");
	actuator.AddString("largv", program);
	if (argument) {
		actuator.AddString("largv", argument);
		command << " " << argument;
	}

	BMessage spec;
	spec.AddString("class", "ShortcutsSpec");
	spec.AddString("command", command);
	spec.AddInt32("key", key);
	// State 0 is "(None)" and state 1 is "Either" in the preferences.
	spec.AddInt32("mcidx", 0);
	spec.AddInt32("mcidx", 0);
	spec.AddInt32("mcidx", modifier == B_COMMAND_KEY);
	spec.AddInt32("mcidx", modifier == B_OPTION_KEY);
	BMessage tester = Modifiers(modifier);
	spec.AddMessage("modtester", &tester);
	spec.AddMessage("act", &actuator);
	return spec;
}


static std::string
SettingsFile(const char* name)
{
	BPath path;
	if (find_directory(B_USER_SETTINGS_DIRECTORY, &path) != B_OK
		|| path.Append(name) != B_OK) {
		return {};
	}
	return path.Path();
}


static bool
HasCommand(const BMessage& settings, const char* prefix)
{
	BMessage spec;
	for (int32 i = 0; settings.FindMessage("spec", i, &spec) == B_OK; i++) {
		const char* command;
		if (spec.FindString("command", &command) == B_OK
			&& strncmp(command, prefix, strlen(prefix)) == 0) {
			return true;
		}
	}
	return false;
}


// A user who changed or removed a shortcut keeps that choice: each group is
// written only while none of its shortcuts exist.
static bool
Shortcuts()
{
	const std::string path = SettingsFile("shortcuts_settings");
	BMessage settings;
	BFile file(path.c_str(), B_READ_ONLY);
	if (file.InitCheck() == B_OK && settings.Unflatten(&file) != B_OK) {
		fprintf(stderr, "probook-sessao: unreadable shortcuts, left alone\n");
		return false;
	}

	bool changed = false;
	if (access(kLauncher, X_OK) == 0 && !HasCommand(settings, kLauncher)) {
		for (uint32 modifier : {(uint32)B_OPTION_KEY, (uint32)B_COMMAND_KEY}) {
			BMessage spec = Shortcut(modifier, kSpace, kLauncher);
			settings.AddMessage("spec", &spec);
		}
		changed = true;
	}
	if (!HasCommand(settings, kSelf)) {
		BMessage spec = Shortcut(B_OPTION_KEY, kKeyM, kSelf, "--menu");
		settings.AddMessage("spec", &spec);
		changed = true;
	}
	if (!changed)
		return true;

	const std::string temporary = path + ".probook";
	BFile out(temporary.c_str(), B_WRITE_ONLY | B_CREATE_FILE | B_ERASE_FILE);
	return out.InitCheck() == B_OK && settings.Flatten(&out) == B_OK
		&& rename(temporary.c_str(), path.c_str()) == 0;
}


static bool
SameFile(const char* first, const char* second)
{
	FILE* a = fopen(first, "rb");
	FILE* b = fopen(second, "rb");
	bool same = a && b;
	while (same) {
		const int x = fgetc(a);
		same = x == fgetc(b);
		if (x == EOF)
			break;
	}
	if (a)
		fclose(a);
	if (b)
		fclose(b);
	return same;
}


static bool
PrefersPortuguese()
{
	char language[32] = {};
	if (FILE* stream = popen("/boot/system/bin/locale -l", "r")) {
		if (!fgets(language, sizeof(language), stream))
			language[0] = 0;
		pclose(stream);
	}
	return strncmp(language, "pt", 2) == 0;
}


// The first boot prompt can save the layout without the dead keys taking
// effect, so an ABNT2 layout is loaded again at every login.
static void
Keyboard(bool first)
{
	if (SameFile(SettingsFile("Key_map").c_str(), kAbnt2)
		|| (first && PrefersPortuguese())) {
		BString command;
		command << "/boot/system/bin/keymap -l '" << kAbnt2 << "'";
		system(command.String());
	}
}


static void
TouchpadSpeed()
{
	BList devices;
	if (get_input_devices(&devices) != B_OK)
		return;
	for (int32 i = 0; i < devices.CountItems(); i++) {
		auto* device = static_cast<BInputDevice*>(devices.ItemAt(i));
		int32 speed;
		if (device->Type() == B_POINTING_DEVICE
			&& strstr(device->Name(), "Touchpad")
			&& get_mouse_speed(device->Name(), &speed) == B_OK
			&& speed == kDefaultSpeed) {
			set_mouse_speed(device->Name(), kTouchpadSpeed);
		}
		delete device;
	}
}


int
main(int argc, char** argv)
{
	if (argc > 1 && !strcmp(argv[1], "--menu")) {
		// The message Haiku's keyboard add-on sends for the Menu key.
		return BMessenger("application/x-vnd.Be-TSKB").SendMessage('BeMn')
			== B_OK ? 0 : 1;
	}
	if (argc > 1 && !strcmp(argv[1], "--modo")) {
		puts(get_scheduler_mode() == SCHEDULER_MODE_POWER_SAVING
			? "frio" : "desempenho");
		return 0;
	}
	if (argc > 1)
		return 2;

	// Restore both choices explicitly. The current CPU driver determines boost policy.
	const bool full = access(SettingsFile("probook_desempenho").c_str(), F_OK) == 0;
	set_scheduler_mode(full ? SCHEDULER_MODE_LOW_LATENCY : SCHEDULER_MODE_POWER_SAVING);

	const std::string marker = SettingsFile("probook_sessao");
	const bool first = access(marker.c_str(), F_OK) != 0;
	Keyboard(first);
	if (first) {
		TouchpadSpeed();
		if (FILE* done = fopen(marker.c_str(), "w"))
			fclose(done);
	}
	return Shortcuts() ? 0 : 1;
}
