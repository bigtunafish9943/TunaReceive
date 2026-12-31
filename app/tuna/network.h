#pragma once

#include <QString>

/// How this PC reaches another: the connection in use, not every one it has.
struct TunaNetwork
{
    QString kind;     // "wired", "wifi", or empty when it can't be told
    int linkMbps = 0;
    int signal = -1;  // Wi-Fi only, 0 to 100; Windows may keep it to itself

    static TunaNetwork read(const QString& address);
};
