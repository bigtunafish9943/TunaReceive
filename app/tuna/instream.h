#pragma once

#include <QHash>
#include <QString>

#include <atomic>
#include <functional>
#include <memory>

#include "SDL_compat.h"
#include "companion.h"
#include "menu.h"
#include "streaming/video/decoder.h"

class Session;

/**
 * TunaReceive's part of a running stream: the quick menu, the controller and keyboard shortcuts,
 * messages on screen, and passing on how the stream is doing. Lives as long as the stream's window.
 */
class InStream
{
public:
    explicit InStream(Session* session);
    ~InStream();

    // The main thread, from the stream's event loop

    /// True when the event was TunaReceive's own and mustn't go any further.
    bool handleEvent(const SDL_Event& event);
    void toggleMenu();
    void windowSize(int width, int height);

    // Any thread
    /// A second of video has gone by.
    void videoSecond(const VIDEO_STATS& stats, uint32_t slowFrames, int videoFormat);
    void say(const QString& text, int ms);
    /// Asked by the renderer once a frame is drawn, before anything goes over it: is a picture wanted?
    bool wantsPicture() { return m_WantPicture.exchange(false); }
    /// The picture, with hdr when it's in HDR10's colours.
    void picture(const QImage& image, bool hdr);
    void takeScreenshot();
    /// Runs this in the stream's event loop, or never if the stream ends first.
    static void onMain(std::function<void()> work);
    static void discard(const SDL_UserEvent& event);

private:
    void openMenu();
    void qualityMenu();
    void commandsMenu();
    void keysMenu();
    void bedtimeMenu();
    void moreMenu();
    void confirmEnd();
    void showInvite(const QString& link);
    void sendKeys(const QVector<short>& keys);
    void setBedtime(int minutes);
    void endStream();
    void endGame();
    bool controllerButton(const SDL_ControllerButtonEvent& event);
    void drawDetails(const VIDEO_STATS& stats, const Companion::Second& now);
    void testPad();
    void passButton(SDL_JoystickID which, Uint8 button, bool down);
    void toggleDetails();

    Session* m_Session;
    StreamMenu m_Menu;
    std::unique_ptr<Companion> m_Companion;
    bool m_HadMouse = false;

    // Which buttons each controller holds, before anything is kept from the PC
    QHash<SDL_JoystickID, uint32_t> m_Held;
    bool m_HomeWaiting = false;  // Home is down, and it isn't known yet whether it's a press or a hold
    SDL_JoystickID m_HomeOn = -1;
    int m_HomePress = 0;
    enum class Combo { None, Details, Replay, Screenshot } m_Combo = Combo::None;
    SDL_JoystickID m_ComboOn = -1;

    int m_BedtimeRound = 0;
    Uint32 m_BedtimeAt = 0;
    std::atomic<int> m_SayRound {0};
    std::atomic<bool> m_WantPicture {false};
    std::atomic<int> m_Height {720};
    // Decoder thread only
    int m_ToldFormat = 0;
    double m_FpsSum = 0;
    int m_Seconds = 0;
    int m_LossSeconds = 0;
    QVector<double> m_Late;
};
