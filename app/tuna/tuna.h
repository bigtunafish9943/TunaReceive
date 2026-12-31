#pragma once

#include <QColor>
#include <QObject>
#include <QStringList>

#include <atomic>

/**
 * What TunaReceive adds to the app it's built on: the colour themes it shares with TunaStream, and
 * the settings for streaming from a TunaStream PC. Kept apart from StreamingPreferences so that
 * Moonlight's own changes can still be merged in.
 */
class Tuna : public QObject
{
    Q_OBJECT

    Q_PROPERTY(QColor navy READ navy NOTIFY themeChanged)
    Q_PROPERTY(QColor deep READ deep NOTIFY themeChanged)
    Q_PROPERTY(QColor surface READ surface NOTIFY themeChanged)
    Q_PROPERTY(QColor surfaceBorder READ surfaceBorder NOTIFY themeChanged)
    Q_PROPERTY(QColor accent READ accent NOTIFY themeChanged)
    Q_PROPERTY(QColor accentSoft READ accentSoft NOTIFY themeChanged)
    Q_PROPERTY(QColor blue READ blue NOTIFY themeChanged)
    Q_PROPERTY(QColor text READ text NOTIFY themeChanged)
    Q_PROPERTY(QColor textSecondary READ textSecondary NOTIFY themeChanged)

    Q_PROPERTY(bool sayFocus READ sayFocus CONSTANT)
    Q_PROPERTY(QStringList themeNames READ themeNames CONSTANT)
    Q_PROPERTY(int themeIndex READ themeIndex WRITE setThemeIndex NOTIFY themeChanged)

    Q_PROPERTY(bool virtualDisplay READ virtualDisplay WRITE setVirtualDisplay NOTIFY settingsChanged)
    Q_PROPERTY(bool adjustToNetwork READ adjustToNetwork WRITE setAdjustToNetwork NOTIFY settingsChanged)
    Q_PROPERTY(bool shareClipboard READ shareClipboard WRITE setShareClipboard NOTIFY settingsChanged)
    Q_PROPERTY(bool desktopOwnScreen READ desktopOwnScreen WRITE setDesktopOwnScreen NOTIFY settingsChanged)

public:
    static Tuna* get();

    QColor navy() const { return colour(0); }
    QColor deep() const { return colour(1); }
    QColor surface() const { return colour(2); }
    QColor surfaceBorder() const { return colour(3); }
    QColor accent() const { return colour(4); }
    QColor accentSoft() const { return colour(5); }
    QColor blue() const { return colour(6); }
    QColor text() const { return colour(7); }
    QColor textSecondary() const { return colour(8); }

    bool sayFocus() const { return qEnvironmentVariableIsSet("TUNA_SAY_FOCUS"); }

    /// "Same as the PC", "Seasonal", then each theme.
    QStringList themeNames() const;
    int themeIndex() const;
    void setThemeIndex(int index);

    /// A TunaStream PC said which theme it wears. Any thread.
    void themeFromPc(const QString& id);

    // Read while a stream starts, which isn't on the main thread
    bool virtualDisplay() const { return m_VirtualDisplay; }
    void setVirtualDisplay(bool on);
    bool desktopOwnScreen() const { return m_DesktopOwnScreen; }
    void setDesktopOwnScreen(bool on);
    bool shareClipboard() const { return m_ShareClipboard; }
    void setShareClipboard(bool on);
    bool adjustToNetwork() const { return m_AdjustToNetwork; }
    void setAdjustToNetwork(bool on);

signals:
    void themeChanged();
    void settingsChanged();

private:
    Tuna();

    QColor colour(int which) const;
    void wearTheme();

    QString m_Choice;    // "pc", "seasonal" or a theme's id
    QString m_PcTheme;   // the PC's, as last heard
    int m_Theme;         // the one worn now
    std::atomic<bool> m_VirtualDisplay;
    std::atomic<bool> m_DesktopOwnScreen;
    std::atomic<bool> m_AdjustToNetwork;
    std::atomic<bool> m_ShareClipboard;
};
