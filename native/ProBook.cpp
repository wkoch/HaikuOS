#include "Efficiency.h"
#include <Application.h>
#include <Button.h>
#include <LayoutBuilder.h>
#include <Screen.h>
#include <Roster.h>
#include <Messenger.h>
#include <cstring>
#include <new>
#include <string>
#include <TextControl.h>
#include <scheduler.h>
#include <StringView.h>
#include <View.h>
#include <Window.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cerrno>
#include <cstdlib>
#include <unistd.h>

enum { kReset = 1001, kDim, kBright, kReport, kABNT, kRecord, kMic, kTone, kListen, kAudioDone, kCool };

// Present when the user chose full speed. probook-sessao reads it at login.
static const char* kFullSpeed = "/boot/home/config/settings/probook_desempenho";

struct AudioJob {
    BMessenger target;
    bool tone, listen;
};

static int32 TestAudio(void* cookie)
{
    auto* job = static_cast<AudioJob*>(cookie);
    char line[160], result[48] = "failed", replay[48] = "skipped";
    char meter[80] = {};
    const char* cmd = job->tone ? "/boot/system/bin/probook-audio --tone"
        : job->listen ? "/boot/system/bin/probook-audio --listen"
        : "/boot/system/bin/probook-audio --test";
    const char* pattern = job->tone ? "audio_output %47[a-z_]" : "audio_input %47[a-z_]";
    if (FILE* stream = popen(cmd, "r")) {
        while (fgets(line, sizeof(line), stream)) {
            unsigned count, span;
            if (sscanf(line, "audio_meter buffers=%u span_ppm=%u", &count, &span) == 2)
                snprintf(meter, sizeof(meter), "buffers=%u span_ppm=%u", count, span);
            else if (sscanf(line, pattern, result) != 1 && job->listen)
                sscanf(line, "audio_replay %47[a-z_]", replay);
        }
        pclose(stream);
    }
    BMessage done(kAudioDone);
    done.AddBool("tone", job->tone);
    done.AddString("result", result);
    done.AddString("meter", meter);
    if (job->listen)
        done.AddString("replay", replay);
    job->target.SendMessage(&done);
    delete job;
    return 0;
}

static const char* MicSummary(const char* result)
{
    if (!strcmp(result, "signal")) return "Há variação no sinal. Confira a voz no gravador.";
    if (!strcmp(result, "low")) return "Sinal baixo. Confira a entrada e o ganho em Mídia.";
    if (!strcmp(result, "flat")) return "Chegaram dados sem variação perceptível.";
    if (!strcmp(result, "no_buffers")) return "A entrada abriu, mas não chegaram dados.";
    if (!strcmp(result, "no_free_output")) return "Entrada ocupada ou sem saída livre. Feche o gravador.";
    if (!strcmp(result, "default_error")) return "Entrada padrão indisponível. Verifique Mídia.";
    if (!strcmp(result, "unknown_format")) return "Chegaram dados em formato não analisado.";
    return "Falha no teste. Salve o relatório para diagnóstico.";
}

// The input server can deliver touch, pen and mouse through the same API.
class Targets : public BView {
public:
    Targets() : BView("pontos", B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE)
    {
        SetExplicitMinSize(BSize(415, 221));
        SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
    }

    // Keep a baseline and the eight most recent rounds in this window only.
    void Capture()
    {
        std::string row = Summary() + "\n";
        if (FILE* input = popen("/boot/system/bin/probook-input", "r")) {
            char line[256];
            while (fgets(line, sizeof(line), input)) {
                if (!strncmp(line, "ELAN", 4) && row.size() < 3000)
                    row += line;
            }
            pclose(input);
        }
        if (used == 9) {
            for (int i = 1; i < 8; ++i)
                history[i] = history[i + 1];
            used--;
        }
        history[used++] = row;
    }

    void Reset()
    {
        Capture();
        if (hits.Count()) Invalidate();
        else if (presses || releases || right) Invalidate(CountsRect());
        hits = {};
        presses = releases = right = 0;
    }

    void PrepareReport() const
    {
        setenv("PROBOOK_PANEL", Summary().c_str(), 1);
        for (int i = 0; i < used; ++i) {
            char key[32];
            snprintf(key, sizeof(key), "PROBOOK_ROUND_%d", i);
            setenv(key, history[i].c_str(), 1);
        }
    }

    std::string Summary() const
    {
        char text[100];
        snprintf(text, sizeof(text), "hits=%u primary=%u secondary=%u up=%u",
            hits.Count(), presses, right, releases);
        return text;
    }

    void MouseUp(BPoint) override
    {
        ++releases;
        Invalidate(CountsRect());
    }

    void Draw(BRect update) override
    {
        BRect frame = Bounds();
        SetHighColor(27, 48, 65);
        FillRoundRect(frame, 8, 8);
        const bool drawTargets = update.top <= Center(8).y + 22;
        for (int i = 0; drawTargets && i < 9; ++i) {
            BPoint p = Center(i);
            if (!update.Intersects(BRect(p.x - 22, p.y - 22, p.x + 22, p.y + 22)))
                continue;
            bool hit = hits.Contains(i);
            SetHighColor(hit ? rgb_color{86, 220, 164, 255}
                             : rgb_color{227, 240, 250, 255});
            FillEllipse(p, 21, 21);
            SetHighColor(27, 48, 65);
            SetLowColor(hit ? rgb_color{86, 220, 164, 255}
                            : rgb_color{227, 240, 250, 255});
            char label[] = {char('1' + i), 0};
            DrawString(label, BPoint(p.x - StringWidth(label) / 2, p.y + 5));
        }
        SetHighColor(227, 240, 250);
        SetLowColor(27, 48, 65);
        char counts[140];
        snprintf(counts, sizeof(counts), "Principal %u     Secundário %u     Liberações %u",
            presses, right, releases);
        DrawString(counts, BPoint(12, frame.bottom - 7));
    }

    void MouseDown(BPoint point) override
    {
        int32 buttons = 0;
        Window()->CurrentMessage()->FindInt32("buttons", &buttons);
        if ((buttons & B_PRIMARY_MOUSE_BUTTON) != 0)
            ++presses;
        if ((buttons & B_SECONDARY_MOUSE_BUTTON) != 0)
            ++right;
        if (buttons & (B_PRIMARY_MOUSE_BUTTON | B_SECONDARY_MOUSE_BUTTON))
            Invalidate(CountsRect());
        if ((buttons & B_PRIMARY_MOUSE_BUTTON) == 0)
            return;
        for (int i = 0; i < 9; ++i) {
            BPoint p = Center(i);
            if (std::hypot(point.x - p.x, point.y - p.y) <= 21) {
                if (hits.Mark(i))
                    Invalidate(BRect(p.x - 22, p.y - 22, p.x + 22, p.y + 22));
                break;
            }
        }
    }

private:
    BRect CountsRect() const
    {
        BRect frame = Bounds();
        frame.top = frame.bottom - 25;
        return frame;
    }

    BPoint Center(int i) const
    {
        return BPoint(32 + (Bounds().Width() - 64) * (i % 3) / 2,
            32 + (Bounds().Height() - 90) * (i / 3) / 2);
    }
    unsigned presses = 0, right = 0, releases = 0;
    std::string history[9];
    int used = 0;
    TargetHits hits;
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
                .Add(cool)
                .Add(new BButton("Brilho −", new BMessage(kDim)))
                .Add(new BButton("Brilho +", new BMessage(kBright)))
            .End()
            .AddGroup(B_HORIZONTAL, 8)
                .Add(new BButton("Ativar ABNT2", new BMessage(kABNT)))
                .Add(tone)
                .Add(mic)
                .Add(record)
            .End()
            .AddGroup(B_HORIZONTAL, 8)
                .Add(sample)
                .Add(listen)
            .End()
            .Add(status)
            .Add(save);
        targets->Capture();
        Brightness(0);
        CenterOnScreen();
    }

    void MessageReceived(BMessage* message) override
    {
        switch (message->what) {
            case kReset: targets->Reset(); break;
            case kDim: Brightness(-0.1f); break;
            case kBright: Brightness(0.1f); break;
            case kCool: {
                const bool full = get_scheduler_mode() == SCHEDULER_MODE_POWER_SAVING;
                if (set_scheduler_mode(full ? SCHEDULER_MODE_LOW_LATENCY
                        : SCHEDULER_MODE_POWER_SAVING) != B_OK) {
                    status->SetText("Não foi possível mudar o modo de energia.");
                    break;
                }
                bool saved;
                if (!full) {
                    saved = unlink(kFullSpeed) == 0 || errno == ENOENT;
                } else {
                    FILE* file = fopen(kFullSpeed, "w");
                    saved = file && fclose(file) == 0;
                }
                cool->SetLabel(CoolLabel());
                status->SetText(!saved ? "Modo alterado só para esta sessão."
                    : full ? "Modo de baixa latência ativado."
                    : "Economia de energia ativada.");
                break;
            }
            case kABNT:
                if (system("/boot/system/bin/probook-abnt2") == 0) {
                    status->SetText("ABNT2 aplicado. Teste os acentos no campo acima.");
                    sample->MakeFocus(true);
                } else
                    status->SetText("Selecione Brazilian (ABNT2) em Keymap.");
                break;
            case kListen:
            case kTone:
            case kMic: {
                if (!mic->IsEnabled())
                    break;
                bool output = message->what == kTone;
                bool replay = message->what == kListen;
                auto* job = new(std::nothrow) AudioJob{BMessenger(this), output, replay};
                thread_id worker = job ? spawn_thread(TestAudio, "probook-audio",
                    B_NORMAL_PRIORITY, job) : B_NO_MEMORY;
                if (worker < 0 || resume_thread(worker) != B_OK) {
                    delete job;
                    status->SetText("Não foi possível iniciar o teste.");
                    break;
                }
                listen->SetEnabled(false);
                mic->SetEnabled(false);
                tone->SetEnabled(false);
                record->SetEnabled(false);
                save->SetEnabled(false);
                status->SetText(output ? "Ouça dois tons curtos."
                    : replay ? "Fale por 4 s. O som será reproduzido em seguida."
                    : "Fale por 4 segundos. O áudio não será salvo.");
                break;
            }
            case kAudioDone: {
                const char* result;
                bool output = false;
                message->FindBool("tone", &output);
                if (message->FindString("result", &result) != B_OK)
                    result = "failed";
                if (output) {
                    setenv("PROBOOK_TONE_RESULT", result, 1);
                    status->SetText(!strcmp(result, "sent")
                        ? "Dois tons enviados. Se não ouviu, confira o volume."
                        : "Falha na saída. Verifique as preferências de Mídia.");
                } else {
                    setenv("PROBOOK_MIC_RESULT", result, 1);
                    const char* meter;
                    unsetenv("PROBOOK_METER");
                    if (message->FindString("meter", &meter) == B_OK && *meter)
                        setenv("PROBOOK_METER", meter, 1);
                    const char* replay;
                    unsetenv("PROBOOK_REPLAY_RESULT");
                    if (message->FindString("replay", &replay) == B_OK) {
                        setenv("PROBOOK_REPLAY_RESULT", replay, 1);
                        if (!strcmp(replay, "sent"))
                            status->SetText("Trecho enviado à saída. Nenhum arquivo foi salvo.");
                        else if (!strcmp(replay, "failed"))
                            status->SetText("Há sinal, mas a reprodução não foi concluída.");
                        else
                            status->SetText(MicSummary(result));
                    } else
                        status->SetText(MicSummary(result));
                }
                listen->SetEnabled(true);
                mic->SetEnabled(true);
                tone->SetEnabled(true);
                record->SetEnabled(true);
                save->SetEnabled(true);
                break;
            }
            case kRecord: {
                status_t result = be_roster->Launch("application/x-vnd.Haiku-SoundRecorder");
                status->SetText(result == B_OK || result == B_ALREADY_RUNNING
                    ? "Grave alguns segundos de voz e reproduza o resultado."
                    : "Abra /boot/system/apps/SoundRecorder.");
                break;
            }
            case kReport:
                targets->PrepareReport();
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

    static const char* CoolLabel()
    {
        return get_scheduler_mode() == SCHEDULER_MODE_POWER_SAVING
            ? "Modo frio: ligado" : "Modo frio: desligado";
    }

    BButton* cool = new BButton(CoolLabel(), new BMessage(kCool));
    BButton* save = new BButton("Salvar relatório na Área de Trabalho", new BMessage(kReport));
    BButton* record = new BButton("Abrir gravador", new BMessage(kRecord));
    BButton* tone = new BButton("Testar saída", new BMessage(kTone));
    BButton* listen = new BButton("Gravar e ouvir (4 s)", new BMessage(kListen));
    BButton* mic = new BButton("Testar microfone (4 s)", new BMessage(kMic));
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
