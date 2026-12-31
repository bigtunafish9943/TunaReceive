#include "tuna.h"

#include <QCoreApplication>
#include <QDate>
#include <QMetaObject>
#include <QSettings>

namespace {

struct Theme {
    const char* id;
    const char* name;
    // navy, deep, surface, surface border, accent, soft accent, blue, text, quieter text
    const char* colours[9];
};

// Named and coloured as in TunaStream and TunaReceive for Android
const Theme THEMES[] = {
    {"deepsea", QT_TRANSLATE_NOOP("Tuna", "Deep Sea"), {"#041431", "#0A2350", "#081A3A", "#142F58", "#0CC8F6", "#8BE6FC", "#0B74D1", "#EEF5FB", "#9FB3CC"}},
    {"reef", QT_TRANSLATE_NOOP("Tuna", "Reef"), {"#1A0A12", "#3A1426", "#26101C", "#4A2036", "#FF7A59", "#FFB8A3", "#E0457B", "#FCEFF3", "#CDA9B6"}},
    {"kelp", QT_TRANSLATE_NOOP("Tuna", "Kelp"), {"#03140E", "#0C3324", "#082319", "#17402F", "#5EE89A", "#B2F6CF", "#23A86A", "#EEFAF3", "#A2C6B5"}},
    {"midnight", QT_TRANSLATE_NOOP("Tuna", "Midnight"), {"#07060F", "#1C1436", "#120E24", "#2A2048", "#B08CFF", "#DCCBFF", "#7651E0", "#F4F1FC", "#B2AACB"}},
    {"gold", QT_TRANSLATE_NOOP("Tuna", "Gold"), {"#120D04", "#33260A", "#211806", "#43330F", "#FFC23D", "#FFE2A3", "#E3892A", "#FCF7EA", "#CABD9E"}},
    {"halloween", QT_TRANSLATE_NOOP("Tuna", "Halloween"), {"#120818", "#2E1238", "#1E0D26", "#3D1A47", "#FF8A1F", "#FFC48F", "#9B5CFF", "#FBF2FF", "#C4AFCC"}},
    {"autumn", QT_TRANSLATE_NOOP("Tuna", "Autumn"), {"#140B05", "#3A1F0C", "#24140A", "#4A2A14", "#FF9F43", "#FFD3A6", "#C0502B", "#FCF3EA", "#CFB49C"}},
    {"winter", QT_TRANSLATE_NOOP("Tuna", "Winter"), {"#06121F", "#15304A", "#0C1E31", "#22405E", "#BDE8FF", "#E6F6FF", "#6FB6E8", "#F3FAFF", "#A9C1D6"}},
    {"summer", QT_TRANSLATE_NOOP("Tuna", "Summer"), {"#03222A", "#0B4552", "#06323C", "#145866", "#FFD23F", "#FFE995", "#FF7A59", "#F2FCFF", "#A7CCD3"}},
};
const int THEME_COUNT = sizeof(THEMES) / sizeof(THEMES[0]);

int themeNamed(const QString& id)
{
    for (int i = 0; i < THEME_COUNT; i++) {
        if (id == QLatin1String(THEMES[i].id)) {
            return i;
        }
    }
    return -1;
}

// The same seasons TunaStream uses
QString season()
{
    const QDate today = QDate::currentDate();
    const int month = today.month();
    const int day = today.day();
    if (month == 10) return "halloween";
    if (month == 11) return "autumn";
    if (month == 12 || (month == 1 && day <= 15)) return "winter";
    if ((month == 6 && day >= 21) || month == 7 || month == 8) return "summer";
    return "deepsea";
}

const char* const PREF_THEME = "tuna/theme";
const char* const PREF_PC_THEME = "tuna/pcTheme";
const char* const PREF_SHARE_CLIPBOARD = "tuna/shareClipboard";
const char* const PREF_ADJUST = "tuna/adjustToNetwork";
const char* const PREF_VIRTUAL_DISPLAY = "tuna/virtualDisplay";
const char* const PREF_DESKTOP_OWN_SCREEN = "tuna/desktopOwnScreen";

}

Tuna* Tuna::get()
{
    // Never destroyed: the QML engine would otherwise think it owns it
    static Tuna* tuna = new Tuna();
    return tuna;
}

Tuna::Tuna()
    : m_Theme(0)
{
    QSettings settings;
    m_Choice = settings.value(PREF_THEME, "pc").toString();
    m_PcTheme = settings.value(PREF_PC_THEME, "deepsea").toString();
    m_ShareClipboard = settings.value(PREF_SHARE_CLIPBOARD, false).toBool();
    m_AdjustToNetwork = settings.value(PREF_ADJUST, true).toBool();
    m_VirtualDisplay = settings.value(PREF_VIRTUAL_DISPLAY, true).toBool();
    m_DesktopOwnScreen = settings.value(PREF_DESKTOP_OWN_SCREEN, false).toBool();
    wearTheme();

    // Belongs to the main thread, whichever thread asked for it first
    moveToThread(QCoreApplication::instance()->thread());
}

QColor Tuna::colour(int which) const
{
    return QColor(QLatin1String(THEMES[m_Theme].colours[which]));
}

void Tuna::wearTheme()
{
    QString id = m_Choice == "pc" ? m_PcTheme : m_Choice;
    if (id == "seasonal") {
        id = season();
    }
    m_Theme = qMax(0, themeNamed(id));
}

QStringList Tuna::themeNames() const
{
    QStringList names;
    names << tr("Same as the PC") << tr("Seasonal");
    for (const Theme& theme : THEMES) {
        names << tr(theme.name);
    }
    return names;
}

int Tuna::themeIndex() const
{
    if (m_Choice == "pc") return 0;
    if (m_Choice == "seasonal") return 1;
    return qMax(0, themeNamed(m_Choice)) + 2;
}

void Tuna::setThemeIndex(int index)
{
    if (index < 0 || index >= THEME_COUNT + 2 || index == themeIndex()) {
        return;
    }
    m_Choice = index == 0 ? QString("pc") : index == 1 ? QString("seasonal") : QString(THEMES[index - 2].id);
    QSettings().setValue(PREF_THEME, m_Choice);
    wearTheme();
    emit themeChanged();
}

void Tuna::themeFromPc(const QString& id)
{
    QMetaObject::invokeMethod(this, [this, id]() {
        if (id == m_PcTheme || themeNamed(id) < 0) {
            return;
        }
        m_PcTheme = id;
        QSettings().setValue(PREF_PC_THEME, id);
        const int before = m_Theme;
        wearTheme();
        if (m_Theme != before) {
            emit themeChanged();
        }
    }, Qt::QueuedConnection);
}

void Tuna::setShareClipboard(bool on)
{
    if (m_ShareClipboard != on) {
        m_ShareClipboard = on;
        QSettings().setValue(PREF_SHARE_CLIPBOARD, on);
        emit settingsChanged();
    }
}

void Tuna::setAdjustToNetwork(bool on)
{
    if (m_AdjustToNetwork != on) {
        m_AdjustToNetwork = on;
        QSettings().setValue(PREF_ADJUST, on);
        emit settingsChanged();
    }
}

void Tuna::setVirtualDisplay(bool on)
{
    if (m_VirtualDisplay != on) {
        m_VirtualDisplay = on;
        QSettings().setValue(PREF_VIRTUAL_DISPLAY, on);
        emit settingsChanged();
    }
}

void Tuna::setDesktopOwnScreen(bool on)
{
    if (m_DesktopOwnScreen != on) {
        m_DesktopOwnScreen = on;
        QSettings().setValue(PREF_DESKTOP_OWN_SCREEN, on);
        emit settingsChanged();
    }
}
