#include "CalendarSettings.h"

#include "core/paths/Paths.h"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonParseError>

#include <algorithm>

namespace goodybox {

namespace {
QString g_dirOverride; // 单测重定向（非线程安全；数据路径仅主线程访问）
}

void CalendarSettings::setDataDirOverride(const QString &dir)
{
    g_dirOverride = dir;
}

QString CalendarSettings::dataDir()
{
    if (!g_dirOverride.isEmpty()) {
        QDir dir(g_dirOverride);
        if (!dir.exists())
            QDir().mkpath(dir.absolutePath());
        return dir.absolutePath();
    }
    QDir dir(Paths::calendarDir()); // 口径唯一出口（收口不改值，单层 env 历史口径）
    if (!dir.exists())
        QDir().mkpath(dir.absolutePath());
    return dir.absolutePath();
}

QString CalendarSettings::settingsPath() { return dataDir() + QStringLiteral("/settings.json"); }

QString CalendarSettings::tasksPath() { return dataDir() + QStringLiteral("/tasks.json"); }

QJsonObject CalendarSettings::toJson() const
{
    return QJsonObject{
        { "X", x },           { "Y", y },                 { "Width", width },
        { "Height", height }, { "SavedDpr", savedDpr },   { "Hidden", hidden },
        { "ShowLunar", showLunar },                       { "ShowWeekNumbers", showWeekNumbers },
        { "ShowEvents", showEvents },                     { "GlassEffect", glassEffect },
        { "FontScale", fontScale },                       { "ShowGuide", showGuide },
        { "ShowNextMonthPill", showNextMonthPill },       { "RemindLeadMinutes", remindLeadMinutes },
        { "AppearanceTheme", appearanceTheme },           { "AppearanceOpacity", appearanceOpacity }
    };
}

void CalendarSettings::fromJson(const QJsonObject &o)
{
    x = o.value("X").toInt(640);
    y = o.value("Y").toInt(20);
    width = o.value("Width").toInt(1260);
    height = o.value("Height").toInt(795);
    savedDpr = o.value("SavedDpr").toDouble(0.0); // 旧档 0=未知（load 侧启发式）
    hidden = o.value("Hidden").toBool(false);
    showLunar = o.value("ShowLunar").toBool(true);
    showWeekNumbers = o.value("ShowWeekNumbers").toBool(true);
    showEvents = o.value("ShowEvents").toBool(true);
    glassEffect = o.value("GlassEffect").toBool(true);
    fontScale = o.value("FontScale").toInt(100);
    showGuide = o.value("ShowGuide").toBool(true);
    showNextMonthPill = o.value("ShowNextMonthPill").toBool(true);
    remindLeadMinutes = o.value("RemindLeadMinutes").toInt(15);
    appearanceTheme = o.value("AppearanceTheme").toString(QStringLiteral("ink"));
    // 20–100 钳制（旧档缺键 → 默认 100，观感与历史版本一致）
    appearanceOpacity =
        std::clamp(o.value("AppearanceOpacity").toInt(100), 20, 100);
}

CalendarSettings CalendarSettings::load()
{
    CalendarSettings s;
    QFile f(settingsPath());
    if (!f.open(QIODevice::ReadOnly))
        return s;
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject())
        return s;
    s.fromJson(doc.object());
    return s;
}

void CalendarSettings::save() const
{
    QJsonDocument doc(toJson());
    QFile f(settingsPath());
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        f.write(doc.toJson(QJsonDocument::Indented));
}

} // namespace goodybox
