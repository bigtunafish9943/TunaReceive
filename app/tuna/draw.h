#pragma once

#include <QColor>
#include <QImage>
#include <QString>
#include <QVector>

/// Pictures drawn over a stream, in TunaReceive's look. Any thread.
namespace TunaDraw {

/// How much bigger than at 1080p things are drawn for a window this tall.
double scaleFor(int windowHeight);

/// Text on a rounded card; the first line is brighter when there are more.
QImage card(const QString& text, double scale, bool compact);

struct Line {
    QString label;
    QString value;
    QColor colour = QColor();  // of a dot before the value, if it has one
};

/// A small table with a title, a name and a value on each line, and a hint under it.
QImage table(const QString& title, const QVector<Line>& lines, const QString& hint, double scale);

/// An HDR10 picture (BT.2020, PQ) as an ordinary one, with paper white where games put it.
QImage fromHdr10(const QImage& picture);

}
