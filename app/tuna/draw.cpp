#include "draw.h"
#include "tuna.h"

#include <QFont>
#include <QFontMetrics>
#include <QPainter>
#include <QtMath>

double TunaDraw::scaleFor(int windowHeight)
{
    return qBound(0.7, windowHeight / 1080.0, 3.0);
}

QImage TunaDraw::card(const QString& text, double scale, bool small)
{
    if (text.isEmpty()) {
        return QImage();
    }

    QFont font(QStringLiteral("Segoe UI"));
    font.setPixelSize(qRound((small ? 19 : 25) * scale));
    font.setWeight(small ? QFont::Normal : QFont::DemiBold);
    const QFontMetrics metrics(font);
    const QStringList lines = text.trimmed().split('\n');
    const int padX = qRound((small ? 18 : 24) * scale);
    const int padY = qRound((small ? 12 : 15) * scale);
    int width = 0;
    for (const QString& line : lines) {
        width = qMax(width, metrics.horizontalAdvance(line));
    }

    QImage image(width + 2 * padX, metrics.lineSpacing() * int(lines.size()) + 2 * padY, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter p(&image);
    p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
    QColor back = Tuna::get()->navy();
    back.setAlpha(small ? 205 : 235);
    p.setBrush(back);
    p.setPen(QPen(Tuna::get()->surfaceBorder(), qMax(1.0, 1.5 * scale)));
    const double inset = qMax(1.0, scale);
    p.drawRoundedRect(QRectF(image.rect()).adjusted(inset, inset, -inset, -inset), 14 * scale, 14 * scale);
    p.setFont(font);
    p.setPen(Tuna::get()->text());
    int y = padY + metrics.ascent();
    for (const QString& line : lines) {
        p.drawText(padX, y, line);
        y += metrics.lineSpacing();
    }
    p.end();
    return image;
}
