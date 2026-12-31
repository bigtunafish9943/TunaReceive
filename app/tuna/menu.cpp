#include "menu.h"
#include "draw.h"
#include "tuna.h"
#include "streaming/video/overlaymanager.h"

#include <QFont>
#include <QFontMetrics>
#include <QPainter>

#define MAX_ROWS_SHOWN 12
#define STICK_THRESHOLD 18000

void StreamMenu::open(const QString& title, const QVector<Row>& rows, const QString& message,
                      std::function<void()> back, const QImage& picture)
{
    m_Generation++;
    m_Title = title;
    m_Message = message;
    m_Rows = rows;
    m_Back = std::move(back);
    m_Picture = picture;
    m_Index = 0;
    m_First = 0;
    for (int i = 0; i < m_Rows.size(); i++) {
        if (m_Rows[i].current) {
            m_Index = i;
        }
    }
    m_Open = true;
    draw();
}

void StreamMenu::close()
{
    if (!m_Open) {
        return;
    }
    m_Generation++;
    m_Open = false;
    m_Rows.clear();
    m_RowRects.clear();
    m_Back = nullptr;
    m_Picture = QImage();
    m_Overlays.setOverlayState(Overlay::OverlayMenu, false);
    if (m_Closed) {
        m_Closed();
    }
}

void StreamMenu::setWindowSize(int width, int height)
{
    if (width <= 0 || height <= 0 || (width == m_WindowWidth && height == m_WindowHeight)) {
        return;
    }
    m_WindowWidth = width;
    m_WindowHeight = height;
    if (m_Open) {
        draw();
    }
}

void StreamMenu::move(int by)
{
    if (m_Rows.isEmpty()) {
        return;
    }
    const int count = int(m_Rows.size());
    m_Index = (m_Index + by + count) % count;
    draw();
}

void StreamMenu::choose(int index)
{
    if (index < 0 || index >= m_Rows.size()) {
        return;
    }
    // Opening another menu replaces the rows, this one's action included
    const std::function<void()> act = m_Rows[index].act;
    const int generation = m_Generation;
    if (act) {
        act();
    }
    if (generation == m_Generation) {
        close();
    }
}

void StreamMenu::goBack()
{
    if (m_Back) {
        const std::function<void()> back = m_Back;
        back();
    }
    else {
        close();
    }
}

int StreamMenu::rowAt(int x, int y) const
{
    const QPoint at(x - (m_WindowWidth - m_Size.width()) / 2, y - (m_WindowHeight - m_Size.height()) / 2);
    for (int i = 0; i < m_RowRects.size(); i++) {
        if (m_RowRects[i].contains(at)) {
            return m_First + i;
        }
    }
    return -1;
}

bool StreamMenu::handleEvent(const SDL_Event& event)
{
    if (!m_Open) {
        return false;
    }

    switch (event.type) {
    case SDL_KEYDOWN:
        switch (event.key.keysym.sym) {
        case SDLK_UP:
            move(-1);
            break;
        case SDLK_DOWN:
        case SDLK_TAB:
            move(1);
            break;
        case SDLK_RETURN:
        case SDLK_KP_ENTER:
        case SDLK_SPACE:
            if (!event.key.repeat) {
                choose(m_Index);
            }
            break;
        case SDLK_ESCAPE:
        case SDLK_BACKSPACE:
            if (!event.key.repeat) {
                goBack();
            }
            break;
        }
        return true;
    case SDL_KEYUP:
        return true;

    case SDL_CONTROLLERBUTTONDOWN:
        switch (event.cbutton.button) {
        case SDL_CONTROLLER_BUTTON_DPAD_UP:
            move(-1);
            break;
        case SDL_CONTROLLER_BUTTON_DPAD_DOWN:
            move(1);
            break;
        case SDL_CONTROLLER_BUTTON_A:
            choose(m_Index);
            break;
        case SDL_CONTROLLER_BUTTON_B:
            goBack();
            break;
        case SDL_CONTROLLER_BUTTON_GUIDE:
        case SDL_CONTROLLER_BUTTON_START:
            close();
            break;
        }
        return true;
    case SDL_CONTROLLERBUTTONUP:
        return true;
    case SDL_CONTROLLERAXISMOTION:
        if (event.caxis.axis == SDL_CONTROLLER_AXIS_LEFTY) {
            // Let go before the next step counts
            const int now = event.caxis.value > STICK_THRESHOLD ? 1 : event.caxis.value < -STICK_THRESHOLD ? -1 : 0;
            if (now != m_StickWas) {
                m_StickWas = now;
                if (now != 0) {
                    move(now);
                }
            }
        }
        return true;

    case SDL_MOUSEMOTION:
    {
        const int row = rowAt(event.motion.x, event.motion.y);
        if (row >= 0 && row != m_Index) {
            m_Index = row;
            draw();
        }
        return true;
    }
    case SDL_MOUSEBUTTONUP:
        if (event.button.button == SDL_BUTTON_LEFT) {
            const int row = rowAt(event.button.x, event.button.y);
            if (row >= 0) {
                choose(row);
            }
        }
        else if (event.button.button == SDL_BUTTON_RIGHT) {
            goBack();
        }
        return true;
    case SDL_MOUSEBUTTONDOWN:
        return true;
    case SDL_MOUSEWHEEL:
        if (event.wheel.y != 0) {
            move(event.wheel.y > 0 ? -1 : 1);
        }
        return true;

    case SDL_FINGERUP:
    {
        const int row = rowAt(int(event.tfinger.x * m_WindowWidth), int(event.tfinger.y * m_WindowHeight));
        if (row >= 0) {
            choose(row);
        }
        else {
            goBack();
        }
        return true;
    }
    case SDL_FINGERDOWN:
    case SDL_FINGERMOTION:
#if SDL_VERSION_ATLEAST(2, 0, 14)
    case SDL_CONTROLLERSENSORUPDATE:
    case SDL_CONTROLLERTOUCHPADDOWN:
    case SDL_CONTROLLERTOUCHPADUP:
    case SDL_CONTROLLERTOUCHPADMOTION:
#endif
        return true;

    default:
        return false;
    }
}

void StreamMenu::draw()
{
    const double s = TunaDraw::scaleFor(m_WindowHeight);
    const auto px = [s](double v) { return qRound(v * s); };
    Tuna* look = Tuna::get();

    QFont titleFont(QStringLiteral("Segoe UI"));
    titleFont.setPixelSize(px(30));
    titleFont.setWeight(QFont::DemiBold);
    QFont rowFont(QStringLiteral("Segoe UI"));
    rowFont.setPixelSize(px(24));
    QFont noteFont(QStringLiteral("Segoe UI"));
    noteFont.setPixelSize(px(20));
    const QFontMetrics titleMetrics(titleFont), rowMetrics(rowFont), noteMetrics(noteFont);

    const int pad = px(28);
    const int rowHeight = px(52);
    int width = qMax(px(600), titleMetrics.horizontalAdvance(m_Title) + 2 * pad);
    for (const Row& row : m_Rows) {
        width = qMax(width, rowMetrics.horizontalAdvance(row.label) + noteMetrics.horizontalAdvance(row.note) + 2 * pad + px(70));
    }
    width = qMin(width, m_WindowWidth - 2 * px(16));

    // As many rows as fit, around the chosen one
    const int titleHeight = pad + titleMetrics.height() + px(14);
    const int inner = width - 2 * pad;
    const int messageHeight = m_Message.isEmpty() ? 0 :
            noteMetrics.boundingRect(QRect(0, 0, inner, 10000), Qt::TextWordWrap, m_Message).height() + px(16);
    const QSize pictureSize = m_Picture.isNull() ? QSize(0, 0) : m_Picture.size();
    const int pictureHeight = m_Picture.isNull() ? 0 : pictureSize.height() + px(18);
    const int hintHeight = noteMetrics.height() + px(18);
    const int room = m_WindowHeight - 2 * px(16) - titleHeight - messageHeight - pictureHeight - hintHeight - px(14);
    const int shown = qMax(1, qMin(qMin(int(m_Rows.size()), MAX_ROWS_SHOWN), room / rowHeight));
    m_First = qBound(qMax(0, m_Index - shown + 1), m_First, m_Index);
    m_First = qBound(0, m_First, qMax(0, int(m_Rows.size()) - shown));

    m_Size = QSize(width, titleHeight + messageHeight + pictureHeight + shown * rowHeight + hintHeight + px(14));
    QImage image(m_Size, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter p(&image);
    p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing | QPainter::SmoothPixmapTransform);

    QColor back = look->navy();
    back.setAlpha(242);
    p.setBrush(back);
    p.setPen(QPen(look->surfaceBorder(), qMax(1.0, 1.5 * s)));
    const double inset = qMax(1.0, s);
    p.drawRoundedRect(QRectF(image.rect()).adjusted(inset, inset, -inset, -inset), 20 * s, 20 * s);

    p.setFont(titleFont);
    p.setPen(look->text());
    p.drawText(pad, pad + titleMetrics.ascent(), titleMetrics.elidedText(m_Title, Qt::ElideRight, inner));
    int y = titleHeight;

    if (!m_Message.isEmpty()) {
        p.setFont(noteFont);
        p.setPen(look->textSecondary());
        p.drawText(QRect(pad, y, inner, messageHeight), Qt::TextWordWrap, m_Message);
        y += messageHeight;
    }
    if (!m_Picture.isNull()) {
        p.drawImage(QPoint((width - pictureSize.width()) / 2, y), m_Picture);
        y += pictureHeight;
    }

    m_RowRects.clear();
    for (int i = m_First; i < m_First + shown && i < m_Rows.size(); i++) {
        const Row& row = m_Rows[i];
        const QRect box(pad - px(14), y, width - 2 * (pad - px(14)), rowHeight);
        m_RowRects.append(box);
        if (i == m_Index) {
            p.setBrush(look->deep());
            p.setPen(QPen(look->accent(), qMax(1.5, 2.5 * s)));
            p.drawRoundedRect(QRectF(box).adjusted(2 * s, 2 * s, -2 * s, -2 * s), 12 * s, 12 * s);
        }
        int right = box.right() - px(14);
        if (!row.note.isEmpty()) {
            p.setFont(noteFont);
            p.setPen(look->textSecondary());
            const int noteWidth = noteMetrics.horizontalAdvance(row.note);
            p.drawText(QRect(right - noteWidth, y, noteWidth, rowHeight), Qt::AlignVCenter | Qt::AlignRight, row.note);
            right -= noteWidth + px(14);
        }
        int left = box.left() + px(14);
        if (row.current) {
            p.setBrush(look->accent());
            p.setPen(Qt::NoPen);
            p.drawEllipse(QPointF(left + 5 * s, y + rowHeight / 2.0), 5 * s, 5 * s);
            left += px(22);
        }
        p.setFont(rowFont);
        p.setPen(i == m_Index ? look->text() : look->accentSoft());
        p.drawText(QRect(left, y, right - left, rowHeight), Qt::AlignVCenter | Qt::AlignLeft,
                   rowMetrics.elidedText(row.label, Qt::ElideRight, right - left));
        y += rowHeight;
    }

    // Said only when there is more than what's shown
    QString hint = QObject::tr("Enter or A chooses, Esc or B goes back");
    if (shown < m_Rows.size()) {
        hint = QObject::tr("%1 of %2").arg(m_Index + 1).arg(m_Rows.size()) + QStringLiteral("   ") + hint;
    }
    p.setFont(noteFont);
    p.setPen(look->textSecondary());
    p.drawText(QRect(pad, y + px(6), inner, hintHeight), Qt::AlignLeft | Qt::AlignVCenter, hint);
    p.end();

    m_Overlays.updateOverlayImage(Overlay::OverlayMenu, image);
    m_Overlays.setOverlayState(Overlay::OverlayMenu, true);
}
