#include "draw.h"
#include "tuna.h"

#include <QFont>
#include <QFontMetrics>
#include <QPainter>
#include <QtMath>

#include <cmath>
#include <vector>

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

QImage TunaDraw::table(const QString& title, const QVector<Line>& lines, const QString& hint, double scale)
{
    const auto px = [scale](double v) { return qRound(v * scale); };
    Tuna* look = Tuna::get();
    QFont plain(QStringLiteral("Segoe UI")), strong(QStringLiteral("Segoe UI")), small(QStringLiteral("Segoe UI"));
    plain.setPixelSize(px(19));
    strong.setPixelSize(px(21));
    strong.setWeight(QFont::DemiBold);
    small.setPixelSize(px(16));
    const QFontMetrics plainMetrics(plain), strongMetrics(strong), smallMetrics(small);

    int labels = 0, values = 0;
    for (const Line& line : lines) {
        labels = qMax(labels, plainMetrics.horizontalAdvance(line.label));
        values = qMax(values, plainMetrics.horizontalAdvance(line.value) + (line.colour.isValid() ? px(20) : 0));
    }
    const int pad = px(18), gap = px(22);
    const int width = qMax(labels + gap + values, qMax(strongMetrics.horizontalAdvance(title), smallMetrics.horizontalAdvance(hint))) + 2 * pad;
    const int height = 2 * px(13) + strongMetrics.lineSpacing() + px(4) + int(lines.size()) * plainMetrics.lineSpacing() + px(4) + smallMetrics.lineSpacing();

    QImage image(width, height, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter p(&image);
    p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
    QColor back = look->navy();
    back.setAlpha(215);
    p.setBrush(back);
    p.setPen(QPen(look->surfaceBorder(), qMax(1.0, 1.5 * scale)));
    const double inset = qMax(1.0, scale);
    p.drawRoundedRect(QRectF(image.rect()).adjusted(inset, inset, -inset, -inset), 14 * scale, 14 * scale);

    int y = px(13);
    p.setFont(strong);
    p.setPen(look->text());
    p.drawText(pad, y + strongMetrics.ascent(), title);
    y += strongMetrics.lineSpacing() + px(4);
    p.setFont(plain);
    for (const Line& line : lines) {
        p.setPen(look->textSecondary());
        p.drawText(pad, y + plainMetrics.ascent(), line.label);
        int x = pad + labels + gap;
        if (line.colour.isValid()) {
            p.setPen(Qt::NoPen);
            p.setBrush(line.colour);
            p.drawEllipse(QPointF(x + 6 * scale, y + plainMetrics.height() / 2.0), 5.5 * scale, 5.5 * scale);
            x += px(20);
        }
        p.setPen(look->text());
        p.drawText(x, y + plainMetrics.ascent(), line.value);
        y += plainMetrics.lineSpacing();
    }
    p.setFont(small);
    p.setPen(look->textSecondary());
    p.drawText(pad, y + px(4) + smallMetrics.ascent(), hint);
    p.end();
    return image;
}

QImage TunaDraw::fromHdr10(const QImage& picture)
{
    const QImage in = picture.convertToFormat(QImage::Format_BGR30);
    QImage out(in.size(), QImage::Format_RGB32);

    // PQ to light, as a share of paper white (203 nits)
    std::vector<float> light(1024);
    for (int i = 0; i < 1024; i++) {
        const double e = std::pow(i / 1023.0, 1 / 78.84375);
        light[i] = float(std::pow(qMax(0.0, e - 0.8359375) / (18.8515625 - 18.6875 * e), 1 / 0.1593017578125) * 10000 / 203);
    }
    // Up to paper white as it is, and what's brighter squeezed into the top; then sRGB
    std::vector<uchar> shown(4096);
    for (int i = 0; i < 4096; i++) {
        const double v = i / 4095.0;
        shown[i] = uchar(qBound(0, qRound(255 * (v <= 0.0031308 ? 12.92 * v : 1.055 * std::pow(v, 1 / 2.4) - 0.055)), 255));
    }
    const auto squeeze = [&shown](float v) {
        const float knee = 0.8f;
        if (v > knee) {
            v = knee + (1 - knee) * (1 - 1 / (1 + (v - knee) / (1 - knee)));
        }
        return shown[qBound(0, int(v * 4095 + 0.5f), 4095)];
    };
    for (int y = 0; y < in.height(); y++) {
        const auto* from = reinterpret_cast<const quint32*>(in.constScanLine(y));
        auto* to = reinterpret_cast<QRgb*>(out.scanLine(y));
        for (int x = 0; x < in.width(); x++) {
            const float r = light[from[x] & 1023], g = light[(from[x] >> 10) & 1023], b = light[(from[x] >> 20) & 1023];
            to[x] = qRgb(squeeze(1.6605f * r - 0.5876f * g - 0.0728f * b),
                         squeeze(-0.1246f * r + 1.1329f * g - 0.0083f * b),
                         squeeze(-0.0182f * r - 0.1006f * g + 1.1187f * b));
        }
    }
    return out;
}
