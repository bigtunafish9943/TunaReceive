#include "instream.h"
#include "companion.h"
#include "draw.h"
#include "qr.h"
#include "tuna.h"
#include "streaming/session.h"

#include <QPainter>
#include <QSettings>

#include <functional>
#include <set>
#include <vector>

#define SDL_CODE_TUNA 300
#define HOLD_MS 500
#define TAP_MS 60

extern "C" int TunaRunServerCommand(unsigned char index);

InStream::InStream(Session* session) :
    m_Session(session),
    m_Menu(session->m_OverlayManager)
{
    Companion::Stream stream;
    stream.width = session->m_StreamConfig.width;
    stream.height = session->m_StreamConfig.height;
    stream.fps = session->m_StreamConfig.fps;
    stream.kbps = session->m_StreamConfig.bitrate;
    m_Companion.reset(new Companion(session->m_Computer.data(), Tuna::get()->adjustToNetwork(), stream,
                                    [this](const QString& text, int ms) { say(text, ms); }));

    m_Menu.onClosed([this]() {
        // The mouse goes back to the PC if that's where it was
        if (m_HadMouse && m_Session->m_InputHandler != nullptr) {
            m_Session->m_InputHandler->setCaptureActive(true);
        }
    });

    // How to get at the menu, until it has been said a few times
    QSettings settings;
    const int said = settings.value("tuna/menuHints", 0).toInt();
    if (qEnvironmentVariableIsSet("TUNA_TEST_PAD")) {
        testPad();
    }
    if (session->m_ScreenFellBack) {
        m_Companion->after(1500, [this]() {
            say(QObject::tr("The PC couldn't make a screen of its own for this, so it's the PC's own screen.\nTunaStream's Troubleshooting page can repair that."), 10000);
        });
    }
    else if (said < 5) {
        settings.setValue("tuna/menuHints", said + 1);
        m_Companion->after(1500, [this]() {
            say(QObject::tr("Quick menu: Ctrl + Alt + Shift + T, or hold Home on the controller"), 7000);
        });
    }
}

/// For the tests: a controller that isn't there, pressing what a person would. Its events come
/// through SDL like any other controller's.
void InStream::testPad()
{
#if SDL_VERSION_ATLEAST(2, 0, 14)
    static SDL_Joystick* pad;
    const auto at = [this](int ms, std::function<void()> then) {
        m_Companion->after(ms, [then]() { onMain(then); });
    };
    const auto press = [](std::vector<int> buttons, bool down) {
        for (int button : buttons) {
            SDL_JoystickSetVirtualButton(pad, button, down ? 1 : 0);
        }
    };
    const auto check = [](const char* what, bool ok) {
        qInfo("Pad test: %s: %s", ok ? "ok" : "FAIL", what);
    };
    const int home = SDL_CONTROLLER_BUTTON_GUIDE, view = SDL_CONTROLLER_BUTTON_BACK, menu = SDL_CONTROLLER_BUTTON_START;
    const int l1 = SDL_CONTROLLER_BUTTON_LEFTSHOULDER, r1 = SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, r3 = SDL_CONTROLLER_BUTTON_RIGHTSTICK;

    at(2000, []() {
        const int index = SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER, SDL_CONTROLLER_AXIS_MAX, SDL_CONTROLLER_BUTTON_MAX, 0);
        pad = index >= 0 ? SDL_JoystickOpen(index) : nullptr;
        qInfo("Pad test: %s", pad ? "a controller is connected" : SDL_GetError());
    });
    at(4000, [=]() { press({home}, true); });
    at(4300, [=]() { check("the menu waits for a hold", !m_Menu.isOpen()); });
    at(5000, [=]() { check("holding Home opens the menu", m_Menu.isOpen()); press({home}, false); });
    at(5300, [=]() { check("it stays open when Home is let go", m_Menu.isOpen()); press({SDL_CONTROLLER_BUTTON_DPAD_DOWN}, true); });
    at(5500, [=]() { press({SDL_CONTROLLER_BUTTON_DPAD_DOWN}, false); });
    at(5700, [=]() { press({SDL_CONTROLLER_BUTTON_B}, true); });
    at(5900, [=]() { check("B closes it", !m_Menu.isOpen()); press({SDL_CONTROLLER_BUTTON_B}, false); });
    at(6200, [=]() { press({home}, true); });
    at(6350, [=]() { press({home}, false); });
    at(7200, [=]() { check("a short press of Home doesn't open it", !m_Menu.isOpen()); });
    at(7300, [=]() { press({view}, true); });
    at(7400, [=]() { press({r3}, true); });
    at(7600, [=]() { press({r3}, false); });
    at(7700, [=]() { press({view}, false); });
    at(7900, [=]() { check("View + R3 shows the details", m_Session->m_OverlayManager.isOverlayEnabled(Overlay::OverlayDebug)); });
    at(8000, [=]() { press({view, l1}, true); });
    at(8200, [=]() { press({r1}, true); });
    at(8400, [=]() { press({r1, l1, view}, false); });
    at(8800, [=]() { check("View + L1 + R1 does nothing", !m_Session->m_OverlayManager.isOverlayEnabled(Overlay::OverlayToast) || m_SayRound <= 1); });
    at(9000, [=]() { SDL_JoystickSetVirtualAxis(pad, SDL_CONTROLLER_AXIS_LEFTX, 20000); press({SDL_CONTROLLER_BUTTON_A}, true); });
    at(9200, [=]() { check("the PC gets its other buttons and sticks", m_Session->m_InputHandler->holds(A_FLAG, 20000)); press({home}, true); });
    at(10000, [=]() { check("Home with A held goes to the PC", !m_Menu.isOpen()); press({home, SDL_CONTROLLER_BUTTON_A}, false); });
    at(10200, [=]() { press({home}, true); });
    at(11000, [=]() { check("everything is let go under the menu", m_Menu.isOpen() && m_Session->m_InputHandler->holds(0, 0)); press({home}, false); });
    at(11300, [=]() { press({menu}, true); });
    at(11500, [=]() { press({menu}, false); check("Menu closes it", !m_Menu.isOpen()); });
    at(12000, [=]() { press({view, menu, l1, r1}, true); });
    at(14000, [=]() { check("View + Menu + L1 + R1 leaves the stream", false); });
#endif
}

InStream::~InStream()
{
    // While everything it might still use is here
    m_Companion->stop();
}

void InStream::onMain(std::function<void()> work)
{
    SDL_Event event = {};
    event.type = SDL_USEREVENT;
    event.user.code = SDL_CODE_TUNA;
    event.user.data1 = new std::function<void()>(std::move(work));
    if (SDL_PushEvent(&event) != 1) {
        discard(event.user);
    }
}

void InStream::discard(const SDL_UserEvent& event)
{
    if (event.code == SDL_CODE_TUNA) {
        delete static_cast<std::function<void()>*>(event.data1);
    }
}

void InStream::say(const QString& text, int ms)
{
    // Whatever was on screen before makes way
    const int round = ++m_SayRound;
    Overlay::OverlayManager& overlays = m_Session->m_OverlayManager;
    overlays.updateOverlayImage(Overlay::OverlayToast, TunaDraw::card(text, TunaDraw::scaleFor(m_Height), false));
    overlays.setOverlayState(Overlay::OverlayToast, true);
    m_Companion->after(ms, [this, round]() {
        if (round == m_SayRound) {
            m_Session->m_OverlayManager.setOverlayState(Overlay::OverlayToast, false);
        }
    });
}

void InStream::windowSize(int width, int height)
{
    m_Height = height;
    m_Session->m_OverlayManager.setDisplayHeight(height);
    m_Menu.setWindowSize(width, height);
}

void InStream::videoSecond(const VIDEO_STATS& stats, uint32_t slowFrames, int videoFormat)
{
    if (stats.totalFrames == 0) {
        return;
    }
    if (videoFormat != m_ToldFormat) {
        m_ToldFormat = videoFormat;
        m_Companion->setCodec(videoFormat & VIDEO_FORMAT_MASK_AV1 ? QStringLiteral("av1") :
                              videoFormat & VIDEO_FORMAT_MASK_H265 ? QStringLiteral("hevc") : QStringLiteral("h264"),
                              videoFormat & VIDEO_FORMAT_MASK_10BIT ? 10 : 8);
    }

    Companion::Second s;
    const double seconds = (LiGetMicroseconds() - stats.measurementStartUs) / 1000000.0;
    s.lossPct = 100.0 * stats.networkDroppedFrames / stats.totalFrames;
    s.fps = seconds > 0 ? stats.receivedFrames / seconds : 0;
    s.slowPct = stats.receivedFrames > 0 ? 100.0 * slowFrames / stats.receivedFrames : 0;
    s.decodeMs = stats.decodedFrames > 0 ? stats.totalDecodeTimeUs / 1000.0 / stats.decodedFrames : 0;
    uint32_t rtt = 0, variance = 0;
    if (LiGetEstimatedRttInfo(&rtt, &variance)) {
        s.rtt = int(rtt);
        s.rttVariance = int(variance);
    }
    // From the PC's screen to this one: its own share, half the round trip, then what's done here
    const double pcMs = stats.framesWithHostProcessingLatency > 0
            ? stats.totalHostProcessingLatency / 10.0 / stats.framesWithHostProcessingLatency : 0;
    s.latencyMs = pcMs + rtt / 2.0 + s.decodeMs +
            (stats.renderedFrames > 0 ? (stats.totalPacerTimeUs + stats.totalRenderTimeUs) / 1000.0 / stats.renderedFrames : 0);
    m_Companion->second(s);

    if (s.fps > 0) {
        m_FpsSum += s.fps;
        m_Seconds++;
    }
    if (s.lossPct > 0) {
        m_LossSeconds++;
    }
    m_Late.append(s.slowPct);
    if (m_Late.size() > 30) {
        m_Late.removeFirst();
    }
    if (m_Session->m_OverlayManager.isOverlayEnabled(Overlay::OverlayDebug)) {
        drawDetails(stats, s);
    }
}

void InStream::drawDetails(const VIDEO_STATS& stats, const Companion::Second& now)
{
    const QColor good(0x4C, 0xD9, 0x7B), fair(0xFF, 0xC1, 0x4D), poor(0xFF, 0x6B, 0x5E);
    const STREAM_CONFIGURATION& stream = m_Session->m_StreamConfig;
    const QJsonObject pc = m_Companion->pc();
    const auto one = [](double v) { return QString::number(v, 'f', 1); };
    const QString comma = QStringLiteral(", ");

    double late = 0;
    for (double pct : m_Late) {
        late += pct / m_Late.size();
    }
    const QString codec = m_ToldFormat & VIDEO_FORMAT_MASK_AV1 ? QStringLiteral("AV1") :
                          m_ToldFormat & VIDEO_FORMAT_MASK_H265 ? QStringLiteral("HEVC") : QStringLiteral("H.264");

    QVector<TunaDraw::Line> lines;
    lines.append({QObject::tr("Picture"), QObject::tr("%1 × %2").arg(m_Session->m_ActiveVideoWidth).arg(m_Session->m_ActiveVideoHeight) + comma + codec +
                  comma + (m_ToldFormat & VIDEO_FORMAT_MASK_10BIT ? QObject::tr("10-bit") : QObject::tr("8-bit"))});
    QString fps = QObject::tr("%1 now").arg(one(now.fps)) + comma + QObject::tr("%1 on average").arg(one(m_Seconds > 0 ? m_FpsSum / m_Seconds : 0)) +
            comma + QObject::tr("set to %1").arg(stream.fps);
    if (pc["fps"].toDouble() > 0) {
        fps += comma + (m_Session->m_Desktop ? QObject::tr("the PC's screen at %1") : QObject::tr("the game at %1")).arg(one(pc["fps"].toDouble()));
    }
    // A screen that stands still has fewer frames to send, and that's no fault of the stream
    const double due = pc["fps"].toDouble() > 0 ? qMin<double>(stream.fps, pc["fps"].toDouble()) : stream.fps;
    lines.append({QObject::tr("Frame rate"), fps, now.fps >= due * 0.95 ? good : now.fps >= due * 0.8 ? fair : poor});
    lines.append({QObject::tr("Delay"), QObject::tr("%1 ms from the PC's screen to this one").arg(qRound(now.latencyMs)) + comma +
                  QObject::tr("network %1 ms").arg(now.rtt) + comma + QObject::tr("decoding %1 ms").arg(one(now.decodeMs))});
    const QColor steady = late < 1 && m_LossSeconds == 0 ? good : late < 5 ? fair : poor;
    lines.append({QObject::tr("How steady"), (steady == good ? QObject::tr("Steady") : steady == fair ? QObject::tr("A few hiccups") : QObject::tr("Choppy")) +
                  ": " + QObject::tr("%1% of frames late in the last 30 s").arg(one(late)) + comma +
                  QObject::tr("%1 s with lost video").arg(m_LossSeconds), steady});
    lines.append({QObject::tr("Bitrate"), QObject::tr("%1 Mbps in use").arg(one(stats.videoMegabitsPerSec)) + comma +
                  QObject::tr("allowed %1 of %2 Mbps").arg(qRound(m_Companion->currentKbps() / 1000.0)).arg(qRound(m_Companion->settingKbps() / 1000.0))});
    const TunaNetwork network = m_Companion->network();
    if (!network.kind.isEmpty()) {
        QString text = network.kind == QLatin1String("wifi") ? QObject::tr("Wi-Fi") : QObject::tr("Wired");
        if (network.signal >= 0) {
            text += comma + QObject::tr("signal %1%").arg(network.signal);
        }
        if (network.linkMbps > 0) {
            text += comma + QObject::tr("link %1 Mbps").arg(network.linkMbps);
        }
        lines.append({QObject::tr("This PC"), text});
    }
    if (!pc.isEmpty()) {
        lines.append({QObject::tr("The other PC"), QObject::tr("encoding %1 ms").arg(one(pc["pcMsAvg"].toDouble())) + comma +
                      QObject::tr("%1% repair data").arg(pc["fecPercent"].toInt())});
    }
    m_Session->m_OverlayManager.updateOverlayImage(Overlay::OverlayDebug,
            TunaDraw::table(QObject::tr("Stream details"), lines, QObject::tr("Ctrl + Alt + Shift + S or View + R3 hides this"),
                            TunaDraw::scaleFor(m_Height)));
}

bool InStream::handleEvent(const SDL_Event& event)
{
    if (event.type == SDL_USEREVENT && event.user.code == SDL_CODE_TUNA) {
        const std::unique_ptr<std::function<void()>> work(static_cast<std::function<void()>*>(event.user.data1));
        (*work)();
        return true;
    }
    if (event.type == SDL_WINDOWEVENT && Tuna::get()->shareClipboard()) {
        if (event.window.event == SDL_WINDOWEVENT_FOCUS_GAINED) {
            char* text = SDL_HasClipboardText() ? SDL_GetClipboardText() : nullptr;
            if (text != nullptr) {
                m_Companion->shareClipboard(QString::fromUtf8(text));
                SDL_free(text);
            }
        }
        else if (event.window.event == SDL_WINDOWEVENT_FOCUS_LOST) {
            m_Companion->fetchClipboardQuietly([](const QString& text) {
                onMain([text]() { SDL_SetClipboardText(text.toUtf8().constData()); });
            });
        }
    }
    if (event.type == SDL_CONTROLLERDEVICEREMOVED) {
        m_Held.remove(event.cdevice.which);
        if (m_HomeOn == event.cdevice.which) {
            m_HomeWaiting = false;
        }
        return false;
    }
    if (event.type == SDL_KEYDOWN && !event.key.repeat && (event.key.keysym.mod & KMOD_CTRL) &&
            (event.key.keysym.mod & KMOD_ALT) && (event.key.keysym.mod & KMOD_SHIFT) &&
            (event.key.keysym.sym == SDLK_t || event.key.keysym.scancode == SDL_SCANCODE_T)) {
        toggleMenu();
        return true;
    }

    const bool wasOpen = m_Menu.isOpen();
    if (event.type == SDL_CONTROLLERBUTTONDOWN || event.type == SDL_CONTROLLERBUTTONUP) {
        uint32_t& held = m_Held[event.cbutton.which];
        if (event.type == SDL_CONTROLLERBUTTONDOWN) {
            held |= 1u << event.cbutton.button;
        }
        else {
            held &= ~(1u << event.cbutton.button);
        }
        if (!wasOpen) {
            return controllerButton(event.cbutton);
        }
    }
    return wasOpen && m_Menu.handleEvent(event);
}

void InStream::passButton(SDL_JoystickID which, Uint8 button, bool down)
{
    SDL_ControllerButtonEvent event = {};
    event.type = down ? SDL_CONTROLLERBUTTONDOWN : SDL_CONTROLLERBUTTONUP;
    event.timestamp = SDL_GetTicks();
    event.which = which;
    event.button = button;
    event.state = down ? SDL_PRESSED : SDL_RELEASED;
    m_Session->m_InputHandler->handleControllerButtonEvent(&event);
}

bool InStream::controllerButton(const SDL_ControllerButtonEvent& event)
{
    const uint32_t held = m_Held.value(event.which);
    const uint32_t home = 1u << SDL_CONTROLLER_BUTTON_GUIDE;
    const bool down = event.type == SDL_CONTROLLERBUTTONDOWN;

    // Home: held opens the menu, and a press goes to the PC as soon as it's let go
    if (event.button == SDL_CONTROLLER_BUTTON_GUIDE) {
        if (down && held == home) {
            m_HomeWaiting = true;
            m_HomeOn = event.which;
            const int press = ++m_HomePress;
            m_Companion->after(HOLD_MS, [this, press]() {
                onMain([this, press]() {
                    if (m_HomeWaiting && press == m_HomePress && !m_Menu.isOpen()) {
                        m_HomeWaiting = false;
                        openMenu();
                    }
                });
            });
            return true;
        }
        if (!down && m_HomeWaiting && m_HomeOn == event.which) {
            m_HomeWaiting = false;
            const SDL_JoystickID which = event.which;
            passButton(which, SDL_CONTROLLER_BUTTON_GUIDE, true);
            m_Companion->after(TAP_MS, [this, which]() {
                onMain([this, which]() { passButton(which, SDL_CONTROLLER_BUTTON_GUIDE, false); });
            });
            return true;
        }
        return false;
    }
    if (down && m_HomeWaiting && m_HomeOn == event.which) {
        // Home together with something else belongs to the PC
        m_HomeWaiting = false;
        passButton(event.which, SDL_CONTROLLER_BUTTON_GUIDE, true);
    }

    // View with R3, L1 or R1. They count when let go, so a longer combination that starts the same
    // way (View, Menu, L1 and R1 leaves the stream) isn't mistaken for one.
    const uint32_t view = 1u << SDL_CONTROLLER_BUTTON_BACK;
    if (down) {
        m_ComboOn = event.which;
        m_Combo = held == (view | 1u << SDL_CONTROLLER_BUTTON_RIGHTSTICK) ? Combo::Details :
                  held == (view | 1u << SDL_CONTROLLER_BUTTON_LEFTSHOULDER) ? Combo::Replay :
                  held == (view | 1u << SDL_CONTROLLER_BUTTON_RIGHTSHOULDER) ? Combo::Screenshot : Combo::None;
    }
    else if (m_Combo != Combo::None && m_ComboOn == event.which) {
        const Combo combo = m_Combo;
        m_Combo = Combo::None;
        if (combo == Combo::Details) {
            toggleDetails();
        }
        else if (combo == Combo::Replay) {
            m_Companion->saveReplay();
        }
        else {
            takeScreenshot();
        }
    }
    return false;
}

void InStream::takeScreenshot()
{
    m_WantPicture = true;
    m_Companion->after(2000, [this]() {
        if (m_WantPicture.exchange(false)) {
            say(QObject::tr("The screenshot couldn't be taken. The picture may be standing still, or this way of drawing it can't be copied."), 5000);
        }
    });
}

void InStream::picture(const QImage& image, bool hdr)
{
    m_Companion->keepPicture(image, hdr, m_Session->m_App.name);
}

void InStream::toggleDetails()
{
    Overlay::OverlayManager& overlays = m_Session->m_OverlayManager;
    overlays.setOverlayState(Overlay::OverlayDebug, !overlays.isOverlayEnabled(Overlay::OverlayDebug));
}

void InStream::toggleMenu()
{
    if (m_Menu.isOpen()) {
        m_Menu.close();
    }
    else {
        openMenu();
    }
}

void InStream::openMenu()
{
    SdlInputHandler* input = m_Session->m_InputHandler;
    if (!m_Menu.isOpen()) {
        // Nothing stays pressed on the PC while the menu has the buttons
        input->letGoOfEverything();
        m_HadMouse = input->isCaptureActive();
        if (m_HadMouse) {
            input->setCaptureActive(false);
        }
    }

    QVector<StreamMenu::Row> rows;
    rows.append({m_Session->m_Desktop ? QObject::tr("Leave the desktop") : QObject::tr("Leave, and keep the game running on the PC"),
                 [this]() { endStream(); }});
    if (!m_Session->m_Desktop) {
        rows.append({QObject::tr("End the game"), [this]() { confirmEnd(); }});
    }
    rows.append({QObject::tr("Stream details"), [this]() { toggleDetails(); }, QObject::tr("View + R3")});
    if (m_Companion->canChangeQuality()) {
        rows.append({QObject::tr("Picture quality"), [this]() { qualityMenu(); },
                     QObject::tr("%1 Mbps").arg(qRound(m_Companion->currentKbps() / 1000.0))});
    }
    rows.append({QObject::tr("Take a screenshot"), [this]() { takeScreenshot(); }, QObject::tr("View + R1")});
    rows.append({QObject::tr("Save a replay"), [this]() { m_Companion->saveReplay(); }, QObject::tr("View + L1")});
    rows.append({QObject::tr("Invite players"), [this]() {
        m_Companion->invitePlayers([this](const QString& link) { onMain([this, link]() { showInvite(link); }); });
    }});
    rows.append({QObject::tr("Copy to the PC"), [this]() {
        char* text = SDL_HasClipboardText() ? SDL_GetClipboardText() : nullptr;
        if (text != nullptr && text[0] != '\0') {
            m_Companion->sendClipboard(QString::fromUtf8(text));
        }
        else {
            say(QObject::tr("There's no text on this PC's clipboard"), 3000);
        }
        SDL_free(text);
    }, QObject::tr("this PC's clipboard")});
    rows.append({QObject::tr("Copy from the PC"), [this]() {
        m_Companion->fetchClipboard([](const QString& text) {
            onMain([text]() { SDL_SetClipboardText(text.toUtf8().constData()); });
        });
    }, QObject::tr("its clipboard")});
    if (!m_Companion->commands().isEmpty()) {
        rows.append({QObject::tr("PC commands"), [this]() { commandsMenu(); }});
    }
    rows.append({QObject::tr("Send keys"), [this]() { keysMenu(); }});
    const Uint32 left = m_BedtimeAt != 0 && !SDL_TICKS_PASSED(SDL_GetTicks(), m_BedtimeAt) ? m_BedtimeAt - SDL_GetTicks() : 0;
    rows.append({QObject::tr("Bedtime timer"), [this]() { bedtimeMenu(); },
                 left > 0 ? QObject::tr("%1 min left").arg((left + 59999) / 60000) : QString()});
    rows.append({QObject::tr("More"), [this]() { moreMenu(); }});
    m_Menu.open(m_Session->m_App.name, rows);
}

void InStream::qualityMenu()
{
    const int setting = qRound(m_Companion->settingKbps() / 1000.0);
    const int current = qRound(m_Companion->currentKbps() / 1000.0);
    // Around the setting: from a quarter of it up to double
    std::set<int, std::greater<int>> choices = {setting};
    for (int mbps : {5, 10, 15, 20, 30, 40, 50, 60, 80, 100, 120, 150, 200, 300}) {
        if (mbps >= setting / 4 && mbps <= qMax(20, setting * 2)) {
            choices.insert(mbps);
        }
    }
    // Between two choices, the nearest is marked
    int nearest = setting;
    for (int mbps : choices) {
        if (qAbs(mbps - current) < qAbs(nearest - current)) {
            nearest = mbps;
        }
    }
    QVector<StreamMenu::Row> rows;
    for (int mbps : choices) {
        rows.append({QObject::tr("%1 Mbps").arg(mbps), [this, mbps]() { m_Companion->setQuality(mbps * 1000); },
                     mbps == setting ? QObject::tr("your setting") : QString(), mbps == nearest});
    }
    m_Menu.open(QObject::tr("Picture quality"), rows, QObject::tr("Higher is sharper, lower is steadier when the connection struggles."),
                [this]() { openMenu(); });
}

void InStream::commandsMenu()
{
    QVector<StreamMenu::Row> rows;
    const QStringList names = m_Companion->commands();
    for (int i = 0; i < names.size() && i < 256; i++) {
        rows.append({names[i], [this, i]() {
            if (TunaRunServerCommand((unsigned char)i) != 0) {
                say(QObject::tr("The PC couldn't be told"), 3000);
            }
        }});
    }
    m_Menu.open(QObject::tr("PC commands"), rows, QString(), [this]() { openMenu(); });
}

void InStream::sendKeys(const QVector<short>& keys)
{
    char modifiers = 0;
    for (short key : keys) {
        modifiers |= key == 0xA0 ? MODIFIER_SHIFT : key == 0xA2 ? MODIFIER_CTRL : key == 0xA4 ? MODIFIER_ALT : key == 0x5B ? MODIFIER_META : 0;
        LiSendKeyboardEvent(short(0x8000 | key), KEY_ACTION_DOWN, modifiers);
    }
    m_Companion->after(TAP_MS, [keys]() {
        onMain([keys]() {
            for (int i = int(keys.size()) - 1; i >= 0; i--) {
                LiSendKeyboardEvent(short(0x8000 | keys[i]), KEY_ACTION_UP, 0);
            }
        });
    });
}

void InStream::keysMenu()
{
    const short shift = 0xA0, ctrl = 0xA2, alt = 0xA4, win = 0x5B, tab = 0x09, enter = 0x0D, esc = 0x1B, left = 0x25;
    const auto f = [](int n) { return short(0x70 + n - 1); };
    const struct { QString name; QVector<short> keys; } combos[] = {
        {QObject::tr("Windows key"), {win}},
        {QObject::tr("Alt + Tab"), {alt, tab}},
        {QObject::tr("Alt + F4, closes a window"), {alt, f(4)}},
        {QObject::tr("Alt + Enter, full screen in many games"), {alt, enter}},
        {QObject::tr("Windows + D, shows the desktop"), {win, 'D'}},
        {QObject::tr("Ctrl + Shift + Esc, Task Manager"), {ctrl, shift, esc}},
        {QObject::tr("Windows + Shift + Left, moves a window to the next screen"), {win, shift, left}},
        {QObject::tr("Windows + G, Game Bar"), {win, 'G'}},
        {QObject::tr("Esc"), {esc}},
        {QObject::tr("F11"), {f(11)}},
    };
    QVector<StreamMenu::Row> rows;
    for (const auto& combo : combos) {
        const QVector<short> keys = combo.keys;
        rows.append({combo.name, [this, keys]() { sendKeys(keys); }});
    }
    m_Menu.open(QObject::tr("Send keys"), rows, QString(), [this]() { openMenu(); });
}

void InStream::setBedtime(int minutes)
{
    const int round = ++m_BedtimeRound;
    if (minutes <= 0) {
        m_BedtimeAt = 0;
        say(QObject::tr("Bedtime timer off"), 2500);
        return;
    }
    const int ms = minutes * 60000;
    m_BedtimeAt = SDL_GetTicks() + ms;
    if (m_BedtimeAt == 0) {
        m_BedtimeAt = 1;
    }
    say(QObject::tr("The stream ends in %1 minutes, and the game stays open on the PC").arg(minutes), 4000);
    m_Companion->after(ms - 60000, [this, round]() {
        onMain([this, round]() {
            if (round == m_BedtimeRound) {
                say(QObject::tr("The stream ends in a minute"), 8000);
            }
        });
    });
    m_Companion->after(ms, [this, round]() {
        onMain([this, round]() {
            if (round == m_BedtimeRound) {
                endStream();
            }
        });
    });
}

void InStream::bedtimeMenu()
{
    QVector<StreamMenu::Row> rows;
    for (int minutes : {15, 30, 45, 60, 90, 120}) {
        rows.append({QObject::tr("%1 minutes").arg(minutes), [this, minutes]() { setBedtime(minutes); }});
    }
    if (m_BedtimeAt != 0) {
        rows.append({QObject::tr("Turn the timer off"), [this]() { setBedtime(0); }});
    }
    m_Menu.open(QObject::tr("Leave the stream in"), rows, QString(), [this]() { openMenu(); });
}

void InStream::moreMenu()
{
    SdlInputHandler* input = m_Session->m_InputHandler;
    QVector<StreamMenu::Row> rows;
    const bool window = !m_Session->m_IsFullScreen;
    rows.append({window ? QObject::tr("Full screen") : QObject::tr("In a window"),
                 [this]() { m_Session->toggleFullscreen(); }, QStringLiteral("Ctrl + Alt + Shift + X")});
    rows.append({QObject::tr("Minimize"), [this]() { SDL_MinimizeWindow(m_Session->m_Window); }, QStringLiteral("Ctrl + Alt + Shift + D")});
    const bool muted = m_Session->m_AudioMuted;
    rows.append({muted ? QObject::tr("Sound on") : QObject::tr("Sound off"), [this, muted]() { m_Session->m_AudioMuted = !muted; },
                 QObject::tr("on this PC")});
    const bool absolute = input->absoluteMouseMode();
    rows.append({absolute ? QObject::tr("Mouse for games") : QObject::tr("Mouse for the desktop"),
                 [input, absolute]() { input->setAbsoluteMouseMode(!absolute); }, QStringLiteral("Ctrl + Alt + Shift + M")});
    const bool sends = input->sendsSystemKeys();
    rows.append({sends ? QObject::tr("Windows key and Alt+Tab for this PC") : QObject::tr("Windows key and Alt+Tab for the other PC"),
                 [input]() { input->toggleSystemKeys(); }, QStringLiteral("Ctrl + Alt + Shift + K")});
    m_Menu.open(QObject::tr("More"), rows, QString(), [this]() { openMenu(); });
}

void InStream::confirmEnd()
{
    // Leave comes first, being the one that loses nothing
    m_Menu.open(QObject::tr("End the game on the PC?"), {
        {QObject::tr("Leave, and keep the game running"), [this]() { endStream(); }},
        {QObject::tr("End the game"), [this]() { endGame(); }},
        {QObject::tr("Keep playing"), nullptr},
    }, QObject::tr("The game closes, and anything not saved is lost."), [this]() { openMenu(); });
}

void InStream::endStream()
{
    SDL_Event event = {};
    event.type = SDL_QUIT;
    event.quit.timestamp = SDL_GetTicks();
    SDL_PushEvent(&event);
}

void InStream::endGame()
{
    m_Session->m_EndGame = true;
    endStream();
}

void InStream::showInvite(const QString& link)
{
    const auto code = QrCode::make(link.toStdString());
    QImage picture;
    if (!code.empty()) {
        const int cells = int(code.size()) + 8;  // with the quiet edge a reader needs
        const int cell = qMax(2, int(360 * TunaDraw::scaleFor(m_Height)) / cells);
        picture = QImage(cells * cell, cells * cell, QImage::Format_ARGB32_Premultiplied);
        picture.fill(Qt::white);
        QPainter p(&picture);
        for (size_t y = 0; y < code.size(); y++) {
            for (size_t x = 0; x < code.size(); x++) {
                if (code[y][x]) {
                    p.fillRect(QRect((int(x) + 4) * cell, (int(y) + 4) * cell, cell, cell), QColor(16, 20, 28));
                }
            }
        }
    }
    if (!m_Menu.isOpen()) {
        // The answer came after the menu closed
        SdlInputHandler* input = m_Session->m_InputHandler;
        input->letGoOfEverything();
        m_HadMouse = input->isCaptureActive();
        if (m_HadMouse) {
            input->setCaptureActive(false);
        }
    }
    m_Menu.open(QObject::tr("Invite players"), {
        {QObject::tr("Done"), nullptr},
        {QObject::tr("Copy the link"), [this, link]() {
            SDL_SetClipboardText(link.toUtf8().constData());
            say(QObject::tr("Link copied"), 2500);
        }},
    }, picture.isNull() ? link : QObject::tr("Scan this with a phone on the same network, and it becomes a controller."), nullptr, picture);
}
