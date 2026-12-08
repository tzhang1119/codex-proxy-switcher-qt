#include "settings.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>

// ---------------------------------------------------------------------------
// ProxyPreset
// ---------------------------------------------------------------------------

QString ProxyPreset::url() const
{
    QString s = scheme.trimmed();
    if (s.isEmpty())
        s = QStringLiteral("http");
    QString h = host.trimmed();
    if (h.isEmpty())
        h = QStringLiteral("127.0.0.1");
    return QStringLiteral("%1://%2:%3").arg(s, h).arg(port);
}

ProxyConfig ProxyPreset::toConfig() const
{
    ProxyConfig cfg;
    cfg.scheme = scheme;
    cfg.host = host;
    cfg.port = port;
    cfg.noProxy = noProxy;
    return cfg;
}

// ---------------------------------------------------------------------------
// AppSettings
// ---------------------------------------------------------------------------

void AppSettings::ensureDefaultPreset()
{
    if (presets.isEmpty())
        presets.append(ProxyPreset());

    if (activePreset < 0 || activePreset >= presets.size())
        activePreset = 0;
}

const ProxyPreset &AppSettings::active() const
{
    static const ProxyPreset fallback;
    if (presets.isEmpty())
        return fallback;
    if (activePreset < 0 || activePreset >= presets.size())
        return presets.first();
    return presets.at(activePreset);
}

ProxyPreset &AppSettings::activeMutable()
{
    ensureDefaultPreset();
    if (activePreset < 0 || activePreset >= presets.size())
        activePreset = 0;
    return presets[activePreset];
}

QString AppSettings::filePath()
{
#if defined(Q_OS_WIN)
    // 必须落在 Roaming（%APPDATA%）：QStandardPaths 的 AppConfigLocation 在 Windows 上
    // 指向 %LOCALAPPDATA%，而原版 .NET 工具用的是 %APPDATA%\CodexProxySwitcher，
    // 只有走同一个文件才能读到原版配置、也才能被原版读到。
    const QString roaming = qEnvironmentVariable("APPDATA");
    if (!roaming.isEmpty())
        return roaming + QStringLiteral("/CodexProxySwitcher/settings.json");
#endif
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    return dir + QStringLiteral("/settings.json");
}

namespace {

// 原版 .NET 工具用的是 PascalCase（ProxyPort / ProxyHost / ProxyScheme），
// 这里按键名做大小写无关查找，两种写法都能读。
QJsonValue findKey(const QJsonObject &o, const QString &key)
{
    auto it = o.constBegin();
    for (; it != o.constEnd(); ++it) {
        if (it.key().compare(key, Qt::CaseInsensitive) == 0)
            return it.value();
    }
    return QJsonValue();
}

bool hasKey(const QJsonObject &o, const QString &key)
{
    return !findKey(o, key).isUndefined();
}

ProxyPreset presetFromJson(const QJsonObject &o)
{
    ProxyPreset p;
    const QJsonValue name = findKey(o, QStringLiteral("name"));
    const QJsonValue scheme = findKey(o, QStringLiteral("scheme"));
    const QJsonValue host = findKey(o, QStringLiteral("host"));
    const QJsonValue port = findKey(o, QStringLiteral("port"));
    const QJsonValue noProxy = findKey(o, QStringLiteral("noProxy"));

    if (name.isString())
        p.name = name.toString(p.name);
    if (scheme.isString() && !scheme.toString().isEmpty())
        p.scheme = scheme.toString();
    if (host.isString())
        p.host = host.toString(p.host);
    if (!port.isUndefined())
        p.port = port.toInt(p.port);
    if (noProxy.isString())
        p.noProxy = noProxy.toString(p.noProxy);

    if (p.port < 1 || p.port > 65535)
        p.port = 7897;
    if (p.name.trimmed().isEmpty())
        p.name = QStringLiteral("默认代理");
    return p;
}

QJsonObject presetToJson(const ProxyPreset &p)
{
    QJsonObject o;
    o.insert(QStringLiteral("name"), p.name);
    o.insert(QStringLiteral("scheme"), p.scheme);
    o.insert(QStringLiteral("host"), p.host);
    o.insert(QStringLiteral("port"), p.port);
    o.insert(QStringLiteral("noProxy"), p.noProxy);
    return o;
}

} // namespace

AppSettings AppSettings::load()
{
    AppSettings s;
    s.presets.clear();  // 构造函数会塞一个默认预设，读盘前必须清掉，否则会多出一条

    QFile f(filePath());
    if (!f.open(QIODevice::ReadOnly))
        return s;

    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();

    if (hasKey(o, QStringLiteral("presets")) && findKey(o, QStringLiteral("presets")).isArray()) {
        const QJsonArray arr = findKey(o, QStringLiteral("presets")).toArray();
        for (const QJsonValue &v : arr) {
            if (v.isObject())
                s.presets.append(presetFromJson(v.toObject()));
        }
    } else if (hasKey(o, QStringLiteral("proxyPort"))) {
        // 旧版（本项目 v0.2 或原版 .NET 工具）只有单个端口 → 迁移成一个预设
        ProxyPreset p;
        p.name = QStringLiteral("默认代理");
        const QJsonValue scheme = findKey(o, QStringLiteral("proxyScheme"));
        if (scheme.isString() && !scheme.toString().isEmpty())
            p.scheme = scheme.toString();
        const QJsonValue host = findKey(o, QStringLiteral("proxyHost"));
        if (host.isString())
            p.host = host.toString(p.host);
        p.port = findKey(o, QStringLiteral("proxyPort")).toInt(p.port);
        const QJsonValue noProxy = findKey(o, QStringLiteral("noProxy"));
        if (noProxy.isString())
            p.noProxy = noProxy.toString(p.noProxy);
        if (p.port < 1 || p.port > 65535)
            p.port = 7897;

        s.presets.append(p);
        // 已经有可用配置的人不该再被“首次配置”问一遍
        s.configured = true;
    }

    const QJsonValue active = findKey(o, QStringLiteral("activePreset"));
    if (!active.isUndefined())
        s.activePreset = active.toInt(0);

    const QJsonValue configured = findKey(o, QStringLiteral("configured"));
    if (!configured.isUndefined())
        s.configured = configured.toBool(s.configured);

    const QJsonValue shortcut = findKey(o, QStringLiteral("shortcutOffered"));
    if (!shortcut.isUndefined())
        s.shortcutOffered = shortcut.toBool(s.shortcutOffered);
    else if (findKey(o, QStringLiteral("DesktopShortcutPrompted")).toBool(false))
        s.shortcutOffered = true;

    const QJsonValue tray = findKey(o, QStringLiteral("closeToTray"));
    if (!tray.isUndefined())
        s.closeToTray = tray.toBool(s.closeToTray);

    const QJsonValue mode = findKey(o, QStringLiteral("lastMode"));
    if (!mode.isUndefined())
        s.lastMode = mode.toInt(s.lastMode);

    const QJsonValue manual = findKey(o, QStringLiteral("manualCodexPath"));
    if (manual.isString())
        s.manualCodexPath = manual.toString();

    // 键名用带连字符的 term-path（配置文件里的原始写法）
    const QJsonValue term = findKey(o, QStringLiteral("term-path"));
    if (term.isString())
        s.termPath = term.toString();

    s.ensureDefaultPreset();
    return s;
}

bool AppSettings::save() const
{
    const QFileInfo info(filePath());
    QDir().mkpath(info.absolutePath());

    QJsonArray arr;
    for (const ProxyPreset &p : presets)
        arr.append(presetToJson(p));

    QJsonObject o;
    o.insert(QStringLiteral("schema"), 3);
    o.insert(QStringLiteral("presets"), arr);
    o.insert(QStringLiteral("activePreset"), activePreset);
    o.insert(QStringLiteral("configured"), configured);
    o.insert(QStringLiteral("shortcutOffered"), shortcutOffered);
    o.insert(QStringLiteral("closeToTray"), closeToTray);
    o.insert(QStringLiteral("lastMode"), lastMode);
    o.insert(QStringLiteral("manualCodexPath"), manualCodexPath);
    o.insert(QStringLiteral("term-path"), termPath);

    // 双写原版 .NET 工具的键名，保证两个版本可以共存互不破坏
    const ProxyPreset &cur = active();
    o.insert(QStringLiteral("ProxyScheme"), cur.scheme);
    o.insert(QStringLiteral("ProxyHost"), cur.host);
    o.insert(QStringLiteral("ProxyPort"), cur.port);
    o.insert(QStringLiteral("ProxyUrl"), cur.url());
    o.insert(QStringLiteral("DesktopShortcutPrompted"), shortcutOffered);

    QSaveFile f(filePath());
    if (!f.open(QIODevice::WriteOnly))
        return false;

    f.write(QJsonDocument(o).toJson(QJsonDocument::Indented));
    return f.commit();
}