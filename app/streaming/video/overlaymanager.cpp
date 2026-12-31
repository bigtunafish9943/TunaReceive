#include "overlaymanager.h"
#include "tuna/draw.h"

#include <QString>

#include <string.h>

using namespace Overlay;

OverlayManager::OverlayManager() :
    m_Renderer(nullptr)
{
    m_Overlays[OverlayType::OverlayDebug].color = {0xD0, 0xD0, 0x00, 0xFF};
    m_Overlays[OverlayType::OverlayDebug].fontSize = 20;

    m_Overlays[OverlayType::OverlayStatusUpdate].color = {0xCC, 0x00, 0x00, 0xFF};
    m_Overlays[OverlayType::OverlayStatusUpdate].fontSize = 36;
}

OverlayManager::~OverlayManager()
{
    for (int i = 0; i < OverlayType::OverlayMax; i++) {
        if (m_Overlays[i].surface != nullptr) {
            SDL_FreeSurface(m_Overlays[i].surface);
        }
    }
}

void OverlayManager::setDisplayHeight(int height)
{
    if (height > 0) {
        m_DisplayHeight.store(height, std::memory_order_relaxed);
    }
}

SDL_Point OverlayManager::place(OverlayType type, int width, int height, int displayWidth, int displayHeight)
{
    const int margin = qRound(16 * TunaDraw::scaleFor(displayHeight));
    SDL_Point at = {0, 0};
    switch (type) {
    case OverlayDebug:
        // Top left
        at = {margin, margin};
        break;
    case OverlayStatusUpdate:
        // Bottom left
        at = {margin, displayHeight - height - margin};
        break;
    case OverlayToast:
        // Top middle
        at = {(displayWidth - width) / 2, margin * 2};
        break;
    default:
        // The middle
        at = {(displayWidth - width) / 2, (displayHeight - height) / 2};
        break;
    }
    at.x = SDL_max(0, at.x);
    at.y = SDL_max(0, at.y);
    return at;
}

void OverlayManager::updateOverlayImage(OverlayType type, const QImage& image)
{
    QMutexLocker lock(&m_OverlayLock);
    m_Overlays[type].image = image;
    if (m_Overlays[type].enabled.load(std::memory_order_relaxed)) {
        notifyOverlayUpdatedLocked(type);
    }
}

bool OverlayManager::isOverlayEnabled(OverlayType type)
{
    return m_Overlays[type].enabled.load(std::memory_order_acquire);
}

std::string OverlayManager::getOverlayText(OverlayType type)
{
    QMutexLocker lock(&m_OverlayLock);
    return m_Overlays[type].text;
}

void OverlayManager::updateOverlayText(OverlayType type, const char* text)
{
    QMutexLocker lock(&m_OverlayLock);
    SDL_utf8strlcpy(m_Overlays[type].text, text, sizeof(m_Overlays[0].text));

    // Only update the overlay state if it's enabled. If it's not enabled,
    // the renderer has already been notified by setOverlayState().
    if (m_Overlays[type].enabled.load(std::memory_order_relaxed)) {
        notifyOverlayUpdatedLocked(type);
    }
}

int OverlayManager::getOverlayFontSize(OverlayType type)
{
    return m_Overlays[type].fontSize;
}

SDL_Surface* OverlayManager::getUpdatedOverlaySurface(OverlayType type)
{
    // If a new surface is available, return it. If not, return nullptr.
    // Caller must free the surface on success.
    return (SDL_Surface*)SDL_AtomicSetPtr((void**)&m_Overlays[type].surface, nullptr);
}

void OverlayManager::setOverlayState(OverlayType type, bool enabled)
{
    QMutexLocker lock(&m_OverlayLock);
    bool stateChanged = m_Overlays[type].enabled.load(std::memory_order_relaxed) != enabled;

    m_Overlays[type].enabled.store(enabled, std::memory_order_release);

    if (stateChanged) {
        if (!enabled) {
            // Set the text to empty string on disable
            m_Overlays[type].text[0] = 0;
            m_Overlays[type].image = QImage();
        }

        notifyOverlayUpdatedLocked(type);
    }
}

SDL_Color OverlayManager::getOverlayColor(OverlayType type)
{
    return m_Overlays[type].color;
}

void OverlayManager::setOverlayRenderer(IOverlayRenderer* renderer)
{
    QMutexLocker lock(&m_OverlayLock);
    m_Renderer = renderer;

    if (m_Renderer != nullptr) {
        // Notify the new renderer of any overlays that are already enabled
        for (int i = 0; i < OverlayType::OverlayMax; i++) {
            if (m_Overlays[i].enabled.load(std::memory_order_relaxed) &&
                    (m_Overlays[i].text[0] != '\0' || !m_Overlays[i].image.isNull())) {
                notifyOverlayUpdatedLocked((OverlayType)i);
            }
        }
    }
}

void OverlayManager::notifyOverlayUpdatedLocked(OverlayType type)
{
    if (m_Renderer == nullptr) {
        return;
    }

    SDL_Surface* newSurface = nullptr;
    if (m_Overlays[type].enabled.load(std::memory_order_relaxed)) {
        QImage image = m_Overlays[type].image;
        if (image.isNull()) {
            image = TunaDraw::card(QString::fromUtf8(m_Overlays[type].text),
                                   TunaDraw::scaleFor(m_DisplayHeight.load(std::memory_order_relaxed)),
                                   type == OverlayDebug);
        }
        if (!image.isNull()) {
            // The renderers blend with straight alpha
            image = image.convertToFormat(QImage::Format_ARGB32);
            newSurface = SDL_CreateRGBSurfaceWithFormat(0, image.width(), image.height(), 32, SDL_PIXELFORMAT_ARGB8888);
            if (newSurface == nullptr) {
                SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                            "SDL_CreateRGBSurfaceWithFormat() failed: %s",
                            SDL_GetError());
                return;
            }
            for (int y = 0; y < image.height(); y++) {
                memcpy((uint8_t*)newSurface->pixels + y * newSurface->pitch, image.constScanLine(y), image.width() * 4);
            }
        }
    }

    // Exchange the old surface with the new one
    SDL_Surface* oldSurface = (SDL_Surface*)SDL_AtomicSetPtr((void**)&m_Overlays[type].surface, newSurface);

    // Notify the renderer
    m_Renderer->notifyOverlayUpdated(type);

    // Free the old surface
    if (oldSurface != nullptr) {
        SDL_FreeSurface(oldSurface);
    }
}
