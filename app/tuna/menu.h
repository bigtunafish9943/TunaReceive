#pragma once

#include <QImage>
#include <QPoint>
#include <QRect>
#include <QString>
#include <QVector>

#include <functional>

#include "SDL_compat.h"

namespace Overlay { class OverlayManager; }

/**
 * A menu drawn over the stream, worked with a controller, the keyboard or the mouse. Main thread only.
 */
class StreamMenu
{
public:
    struct Row {
        QString label;
        std::function<void()> act;  // may open another menu; without one, the menu closes
        QString note = QString();   // at the right-hand side
        bool current = false;       // the choice in use now
    };

    explicit StreamMenu(Overlay::OverlayManager& overlays) : m_Overlays(overlays) {}

    /// @param back what B or Escape does; nothing closes the menu
    void open(const QString& title, const QVector<Row>& rows, const QString& message = QString(),
              std::function<void()> back = nullptr, const QImage& picture = QImage());
    void close();
    bool isOpen() const { return m_Open; }

    /// Called when the last menu closes, however it closed.
    void onClosed(std::function<void()> closed) { m_Closed = std::move(closed); }

    /// The size of the window it's drawn in.
    void setWindowSize(int width, int height);

    /// True when the menu used the event, which then mustn't reach the PC.
    bool handleEvent(const SDL_Event& event);

private:
    void draw();
    void move(int by);
    void choose(int index);
    void goBack();
    int rowAt(int x, int y) const;

    Overlay::OverlayManager& m_Overlays;
    bool m_Open = false;
    int m_Generation = 0;
    QString m_Title;
    QString m_Message;
    QImage m_Picture;
    QVector<Row> m_Rows;
    std::function<void()> m_Back;
    std::function<void()> m_Closed;
    int m_Index = 0;
    int m_First = 0;  // the first row shown, when there are more than fit
    int m_StickWas = 0;
    int m_WindowWidth = 1280;
    int m_WindowHeight = 720;
    QSize m_Size;
    QVector<QRect> m_RowRects;  // those shown, from m_First
};
