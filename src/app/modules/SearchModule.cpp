#include "SearchModule.h"

#include <QCoreApplication>
#include <QTimer>

#include "../AppServices.h"
#include "core/paths/Paths.h"
#include "core/search/SearchEngine.h"
#include "core/settings/Settings.h"
#include "ui/search/SearchWindow.h"

namespace goodybox {

SearchModule::SearchModule(QObject *parent)
    : QObject(parent)
{
}

void SearchModule::init(AppServices &services)
{
    m_services = &services;

    // 唤起热键：默认 Ctrl+Q（T-097 批注用户拍板，原 Alt+Q 退役；设置页可配
    // hotkey/searchVk|searchMod）。回调在热键原生事件过滤器栈中直发——
    // GUI 操作延迟到事件循环（DshModule 同款）
    services.registerHotKey(Settings::instance().searchHotKeyVk(),
                            Settings::instance().searchHotKeyModifiers(), [this] {
        QTimer::singleShot(0, QCoreApplication::instance(),
                           [this] { toggleWindow(); });
    }, QStringLiteral("search"));

    // 托盘入口已撤（2026-12-01 用户指示：全局搜索仅由热键给出，设置收口在
    // 设置页「快捷键/全盘秒搜」组）——searchEngineStatus/Rebuild 槽供其消费
    services.searchEngineStatus = [this] {
        return m_engine ? m_engine->currentStatus() : QString();
    };
    services.searchEngineRebuild = [this] {
        if (m_engine)
            m_engine->requestRebuildAll();
    };

    // 引擎：快照目录主线程取好传入（Paths 仅主线程安全的口径）；索引在
    // worker 线程后台建立，不阻塞启动（首建十几秒，其后快照秒加载）
    m_engine = new SearchEngine(this);
    m_engine->start(Paths::searchIndexDir());

    m_window = new SearchWindow(m_engine);
}

void SearchModule::shutdown()
{
    // worker 线程必须先收口（引擎析构兜底二次调用幂等）；窗口随后销毁
    if (m_engine) {
        m_engine->stop();
        m_engine->deleteLater();
        m_engine = nullptr;
    }
    if (m_window) {
        m_window->deleteLater();
        m_window = nullptr;
    }
    if (m_services) {
        m_services->searchEngineStatus = nullptr;  // T-097
        m_services->searchEngineRebuild = nullptr; // T-097
    }
    m_services = nullptr; // 热键随 GlobalHotKey 析构注销；托盘项随应用退出
}

void SearchModule::toggleWindow()
{
    if (m_window)
        m_window->togglePopup();
}

} // namespace goodybox
