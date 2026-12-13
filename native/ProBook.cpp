#include <Application.h>
#include <Button.h>
#include <LayoutBuilder.h>
#include <Screen.h>
#include <Roster.h>
#include <TextControl.h>
#include <StringView.h>
#include <View.h>
#include <Window.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

enum { kReset = 1001, kDim, kBright, kReport, kABNT, kRecord };

// The input server can deliver touch, pen and mouse through the same API.
class Targets : public BView {
public:
    Targets() : BView("pontos", B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE)
    {
        SetExplicitMinSize(BSize(390, 195));
        SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
    }

    void Reset() { hits = 0; Invalidate(); }

    void Draw(BRect) override
    {
        BRect frame = Bounds();
        SetHighColor(27, 48, 65);
        FillRoundRect(frame, 8, 8);
        for (int i = 0; i < 9; ++i) {
            BPoint p = Center(i);
            bool hit = hits & (1 << i);
            SetHighColor(hit ? rgb_color{86, 220, 164, 255}
                             : rgb_color{227, 240, 250, 255});
            FillEllipse(p, 21, 21);
            SetHighColor(27, 48, 65);
            SetLowColor(hit ? rgb_color{86, 220, 164, 255}
                            : rgb_color{227, 240, 250, 255});
            char label[] = {char('1' + i), 0};
            DrawString(label, BPoint(p.x - StringWidth(label) / 2, p.y + 5));
        }
    }

    void MouseDown(BPoint point) override
    {
        for (int i = 0; i < 9; ++i) {
            BPoint p = Center(i);
            if (std::hypot(point.x - p.x, point.y - p.y) <= 21)
                hits |= 1 << i;
        }
        Invalidate();
    }

private:
    BPoint Center(int i) const
    {
        return BPoint(32 + (Bounds().Width() - 64) * (i % 3) / 2,
            32 + (Bounds().Height() - 64) * (i / 3) / 2);
    }
    int hits = 0;
};

class Panel : public BWindow {
public:
    Panel() : BWindow(BRect(0, 0, 568, 492), "ProBook x360 435 G7",
        B_TITLED_WINDOW, B_QUIT_ON_WINDOW_CLOSE | B_AUTO_UPDATE_SIZE_LIMITS)
    {
        BScreen screen(this);
        BRect frame = screen.Frame();
        char title[128];
        snprintf(title, sizeof(title), "Tela  %.0f × %.0f    |    Painel de fábrica  1920 × 1080",
            frame.Width() + 1, frame.Height() + 1);
        BLayoutBuilder::Group<>(this, B_VERTICAL, 10)
            .SetInsets(14)
            .Add(new BStringView("tela", title))
            .Add(new BStringView("teste", "Toque nos nove alvos. O mouse também marca os pontos."))
            .Add(targets, 1)
            .AddGroup(B_HORIZONTAL, 8)
                .Add(new BButton("Reiniciar teste", new BMessage(kReset)))
                .AddGlue()
                .Add(new BButton("Brilho −", new BMessage(kDim)))
                .Add(new BButton("Brilho +", new BMessage(kBright)))
            .End()
            .AddGroup(B_HORIZONTAL, 8)
                .Add(new BButton("Ativar ABNT2", new BMessage(kABNT)))
                .Add(new BButton("Abrir gravador", new BMessage(kRecord)))
            .End()
            .Add(sample)
            .Add(status)
            .Add(new BButton("Salvar relatório na Área de Trabalho", new BMessage(kReport)));
        Brightness(0);
        CenterOnScreen();
    }

    void MessageReceived(BMessage* message) override
    {
        switch (message->what) {
            case kReset: targets->Reset(); break;
            case kDim: Brightness(-0.1f); break;
            case kBright: Brightness(0.1f); break;
            case kABNT:
                if (system("/boot/system/bin/probook-abnt2") == 0) {
                    status->SetText("ABNT2 aplicado. Teste os acentos no campo acima.");
                    sample->MakeFocus(true);
                } else
                    status->SetText("Selecione Brazilian (ABNT2) em Keymap.");
                break;
            case kRecord: {
                status_t result = be_roster->Launch("application/x-vnd.Haiku-SoundRecorder");
                status->SetText(result == B_OK || result == B_ALREADY_RUNNING
                    ? "Grave alguns segundos de voz e reproduza o resultado."
                    : "Abra /boot/system/apps/SoundRecorder.");
                break;
            }
            case kReport:
                status->SetText(system("/boot/system/bin/probook-report") == 0
                    ? "Relatório salvo em Desktop. Revise antes de compartilhar."
                    : "Falha ao gerar relatório. Rode probook-report no Terminal.");
                break;
            default: BWindow::MessageReceived(message);
        }
    }

private:
    void Brightness(float step)
    {
        BScreen screen(this);
        float value;
        if (screen.GetBrightness(&value) != B_OK || !std::isfinite(value)) {
            status->SetText("O driver de vídeo não informou o brilho.");
            return;
        }
        if (step != 0) {
            value = std::clamp(value + step, 0.1f, 1.0f);
            if (screen.SetBrightness(value) != B_OK || screen.GetBrightness(&value) != B_OK) {
                status->SetText("Não foi possível ajustar ou confirmar o brilho.");
                return;
            }
        }
        char text[80];
        snprintf(text, sizeof(text), "Brilho informado pelo driver     %.0f%%", value * 100);
        status->SetText(text);
    }

    BTextControl* sample = new BTextControl("Teste de teclado", "Digite  ação  café  ?  /", "", nullptr);
    Targets* targets = new Targets();
    BStringView* status = new BStringView("estado", "");
};

int main()
{
    BApplication app("application/x-vnd.wkoch-ProBook");
    (new Panel())->Show();
    app.Run();
    return 0;
}
