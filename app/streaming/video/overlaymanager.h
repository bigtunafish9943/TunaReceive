#pragma once

#include <QImage>
#include <QMutex>

#include <atomic>
#include <string>

#include "SDL_compat.h"

namespace Overlay {

enum OverlayType {
    OverlayDebug,
    OverlayStatusUpdate,
    OverlayToast,  // a short message from TunaReceive or the PC
    OverlayMenu,   // the quick menu; last, so it's drawn over the others
    OverlayMax
};

class IOverlayRenderer
{
public:
    virtual ~IOverlayRenderer() = default;

    virtual void notifyOverlayUpdated(OverlayType type) = 0;
};

class OverlayManager
{
public:
    OverlayManager();
    ~OverlayManager();

    bool isOverlayEnabled(OverlayType type);
    std::string getOverlayText(OverlayType type);
    void updateOverlayText(OverlayType type, const char* text);
    /// A ready-made picture instead of text.
    void updateOverlayImage(OverlayType type, const QImage& image);
    void setOverlayState(OverlayType type, bool enabled);
    SDL_Color getOverlayColor(OverlayType type);
    int getOverlayFontSize(OverlayType type);
    SDL_Surface* getUpdatedOverlaySurface(OverlayType type);

    void setOverlayRenderer(IOverlayRenderer* renderer);

    /// How tall the window is, for the size of the text.
    void setDisplayHeight(int height);

    /// Where an overlay goes: its top left corner, counted from the display's top left.
    static SDL_Point place(OverlayType type, int width, int height, int displayWidth, int displayHeight);

private:
    void notifyOverlayUpdatedLocked(OverlayType type);

    struct {
        std::atomic<bool> enabled {false};
        int fontSize = 0;
        SDL_Color color = {};
        char text[1024] = {};
        QImage image;

        SDL_Surface* surface = nullptr;
    } m_Overlays[OverlayMax];
    IOverlayRenderer* m_Renderer;
    std::atomic<int> m_DisplayHeight {1080};
    QMutex m_OverlayLock;
};

}
