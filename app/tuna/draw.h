#pragma once

#include <QImage>
#include <QString>

/// Pictures drawn over a stream, in TunaReceive's look. Any thread.
namespace TunaDraw {

/// How much bigger than at 1080p things are drawn for a window this tall.
double scaleFor(int windowHeight);

/// Text on a rounded card; the first line is brighter when there are more.
QImage card(const QString& text, double scale, bool small);

/// An HDR10 picture (BT.2020, PQ) as an ordinary one, with paper white where games put it.
QImage fromHdr10(const QImage& picture);

}
