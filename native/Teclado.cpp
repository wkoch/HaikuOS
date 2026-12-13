// On-screen PT-BR keyboard. The device accepts only a show request from
// the launcher. Characters come from the visible keys inside this window.
#include <Application.h>
#include <Input.h>
#include <Message.h>

static const char kName[] = "ProBook PT-BR";
static constexpr uint32 kShow = 'pbVK';

#ifdef LAUNCHER
#include <Alert.h>
int main()
{
    BApplication app("application/x-vnd.wkoch-ProBookKeyboard");
    BInputDevice* device = find_input_device(kName);
    BMessage request;
    auto result = device ? device->Control(kShow, &request) : B_ERROR;
    delete device;
    if (result != B_OK) {
        (new BAlert("Teclado", "O teclado virtual não está ativo. Reinicie "
            "o Haiku após instalar o pacote probook_teclado.", "OK"))->Go();
        return 1;
    }
    return 0;
}
#else
#include <InputServerDevice.h>
#include <Screen.h>
#include <View.h>
#include <Window.h>
#include <algorithm>
#include <new>
#include <string.h>

namespace {
struct Key {
    int code;
    const char* normal;
    const char* upper;
    const char* label = nullptr;
    int span = 1;
};

enum { kCase = -1, kClose = -2, kMove = -3 };
constexpr int columns = 12;
const Key keys[] = {
    {0x3c,"á","Á"}, {0x3c,"à","À"}, {0x3c,"â","Â"}, {0x3c,"ã","Ã"},
    {0x29,"é","É"}, {0x29,"ê","Ê"}, {0x2e,"í","Í"}, {0x2f,"ó","Ó"},
    {0x2f,"ô","Ô"}, {0x2f,"õ","Õ"}, {0x2d,"ú","Ú"}, {kClose,"","","Fechar"},

    {0x12,"1","!"}, {0x13,"2","@"}, {0x14,"3","#"}, {0x15,"4","$"},
    {0x16,"5","%"}, {0x17,"6","^"}, {0x18,"7","&"}, {0x19,"8","*"},
    {0x1a,"9","("}, {0x1b,"0",")"}, {0x1c,"-","_"}, {0x1d,"=","+"},

    {0x27,"q","Q"}, {0x28,"w","W"}, {0x29,"e","E"}, {0x2a,"r","R"},
    {0x2b,"t","T"}, {0x2c,"y","Y"}, {0x2d,"u","U"}, {0x2e,"i","I"},
    {0x2f,"o","O"}, {0x30,"p","P"}, {0x1e,"\b","\b","Apagar",2},

    {0x3c,"a","A"}, {0x3d,"s","S"}, {0x3e,"d","D"}, {0x3f,"f","F"},
    {0x40,"g","G"}, {0x41,"h","H"}, {0x42,"j","J"}, {0x43,"k","K"},
    {0x44,"l","L"}, {0x45,"ç","Ç"}, {0x47,"\n","\n","Enter",2},

    {kCase,"","","Shift"}, {0x4c,"z","Z"}, {0x4d,"x","X"}, {0x4e,"c","C"},
    {0x4f,"v","V"}, {0x50,"b","B"}, {0x51,"n","N"}, {0x52,"m","M"},
    {0x53,",","<"}, {0x54,".",">"}, {0x55,";",":"}, {0x6b,"/","?"},

    {kMove,"","","Mover"}, {0x26,"\t","\t","Tab"}, {0x11,"'","\""},
    {0x5e," "," ","Espaço",5}, {0x32,"[","{"}, {0x33,"]","}"},
    {0x61,"\x1c","\x1c","←"}, {0x63,"\x1d","\x1d","→"}
};

class Board : public BView {
public:
    Board(BRect frame, BInputServerDevice& device)
        : BView(frame, "teclas", B_FOLLOW_ALL, B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE),
          fDevice(device)
    {
        SetViewColor(24, 42, 56);
    }

    void Draw(BRect) override
    {
        int position = 0;
        for (const auto& key : keys) {
            BRect r = Rect(position, key.span);
            position += key.span;
            bool selected = (&key == fPressed) || (key.code == kCase && fUpper);
            rgb_color color = selected ? rgb_color{86, 220, 164, 255}
                : key.label ? rgb_color{183, 211, 228, 255} : rgb_color{241, 247, 249, 255};
            SetHighColor(color);
            FillRoundRect(r, 5, 5);
            SetLowColor(color);
            SetHighColor(17, 36, 49);
            const char* label = key.label ? key.label : Text(key);
            float size = std::min(r.Height() * .45f, r.Width() * (key.label ? .22f : .4f));
            SetFontSize(size);
            float width = StringWidth(label);
            if (width > r.Width() - 4)
                SetFontSize(size * (r.Width() - 4) / width);
            font_height metrics;
            GetFontHeight(&metrics);
            DrawString(label, BPoint(r.left + (r.Width() - StringWidth(label)) / 2,
                r.top + (r.Height() + metrics.ascent - metrics.descent) / 2));
        }
    }

    void MouseDown(BPoint p) override
    {
        fPressed = Hit(p);
        SetMouseEventMask(B_POINTER_EVENTS);
        Invalidate();
    }

    void MouseUp(BPoint p) override
    {
        const Key* key = fPressed;
        fPressed = nullptr;
        Invalidate();
        if (!key || Hit(p) != key)
            return;
        if (key->code == kClose) {
            fUpper = false;
            Window()->Hide();
        } else if (key->code == kMove) {
            fTop = !fTop;
            Place();
        } else if (key->code == kCase) {
            fUpper = !fUpper;
        } else {
            Send(*key, B_KEY_DOWN);
            Send(*key, B_KEY_UP);
            fUpper = false;
        }
    }

    void Place()
    {
        BRect screen = BScreen(Window()).Frame();
        float width = std::min(1056.f, screen.Width() - 16);
        float height = std::min(354.f, screen.Height() * .42f);
        Window()->ResizeTo(width, height);
        Window()->MoveTo(screen.left + (screen.Width() - width) / 2,
            fTop ? screen.top + 7 : screen.bottom - height - 7);
    }

private:
    BRect Rect(int index, int span) const
    {
        float w = Bounds().Width() / columns, h = Bounds().Height() / 6;
        int x = index % columns, y = index / columns;
        return BRect(x * w + 3, y * h + 3, (x + span) * w - 3, (y + 1) * h - 3);
    }

    const Key* Hit(BPoint p) const
    {
        int pos = 0;
        for (const auto& key : keys) {
            if (Rect(pos, key.span).Contains(p))
                return &key;
            pos += key.span;
        }
        return nullptr;
    }

    const char* Text(const Key& key) const { return fUpper ? key.upper : key.normal; }

    void Send(const Key& key, uint32 what)
    {
        BMessage* event = new(std::nothrow) BMessage(what);
        if (!event)
            return;
        const char* bytes = Text(key);
        const auto* raw = reinterpret_cast<const unsigned char*>(key.normal);
        // Keys use either ASCII or a single two-byte UTF-8 code point.
        int32 ch = raw[0] < 128 ? raw[0] : ((raw[0] & 31) << 6) | (raw[1] & 63);
        event->AddInt64("when", system_time());
        event->AddInt32("key", key.code);
        event->AddInt32("raw_char", ch);
        event->AddString("bytes", bytes);
        for (const char* c = bytes; *c; ++c)
            event->AddInt8("byte", *c);
        // Shift affects the next character only. Do not change physical key state.
        if (fDevice.EnqueueMessage(event) != B_OK)
            delete event;
    }

    BInputServerDevice& fDevice;
    const Key* fPressed = nullptr;
    bool fUpper = false;
    bool fTop = false;
};

class Keyboard : public BWindow {
public:
    Keyboard(BInputServerDevice& device)
        : BWindow(BRect(0, 0, 840, 290), kName, B_NO_BORDER_WINDOW_LOOK,
            B_FLOATING_ALL_WINDOW_FEEL, B_AVOID_FOCUS | B_WILL_ACCEPT_FIRST_CLICK,
            B_ALL_WORKSPACES), fBoard(new Board(Bounds(), device))
    {
        AddChild(fBoard);
    }

    void MessageReceived(BMessage* msg) override
    {
        if (msg->what == kShow) {
            fBoard->Place();
            if (IsHidden())
                Show();
        } else {
            BWindow::MessageReceived(msg);
        }
    }

    bool QuitRequested() override
    {
        if (!IsHidden())
            Hide();
        return false;
    }

    void ScreenChanged(BRect, color_space) override { fBoard->Place(); }

private:
    Board* fBoard;
};

class Device : public BInputServerDevice {
public:
    status_t InitCheck() override
    {
        static input_device_ref keyboard = {const_cast<char*>(kName), B_KEYBOARD_DEVICE, nullptr};
        input_device_ref* list[] = {&keyboard, nullptr};
        return RegisterDevices(list);
    }

    status_t Start(const char*, void*) override { return B_OK; }

    status_t Control(const char*, void*, uint32 code, BMessage*) override
    {
        if (code != kShow)
            return B_OK;
        if (!fWindow) {
            fWindow = new(std::nothrow) Keyboard(*this);
            if (!fWindow)
                return B_NO_MEMORY;
            fWindow->Run();
        }
        return fWindow->PostMessage(kShow);
    }

    status_t Stop(const char*, void*) override
    {
        if (fWindow && fWindow->Lock())
            fWindow->Quit();
        fWindow = nullptr;
        return B_OK;
    }

    ~Device() override { Stop(nullptr, nullptr); }

private:
    Keyboard* fWindow = nullptr;
};
} // namespace

extern "C" BInputServerDevice* instantiate_input_device()
{
    return new(std::nothrow) Device();
}
#endif
